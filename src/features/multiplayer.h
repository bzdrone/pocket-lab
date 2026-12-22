#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "engine/net/connection.h"
#include "engine/node.h"
#include "engine/scene_tree.h"

namespace pocket {

// Shared multiplayer session code (src/features/PLAN.md, "Multiplayer
// sessions"). Rooms, membership and transport stay in ServerSession; each
// game keeps its own simulation, snapshots and admission rules.

// Session messages share each game channel with the game's own messages.
// Their first byte is at or above kSessionMessageBase, so games number
// their own message types below it.
constexpr uint8_t kSessionMessageBase = 0xF0;

enum class SessionMessage : uint8_t { None, Welcome, Refused };

// Sent by the host when it admits a client into a slot.
struct SessionWelcome {
    int slot = 0;
    int slot_count = 0;
    int tick_rate = 60;
    uint64_t server_tick = 0;
};

bool send_session_welcome(Connection& conn, const SessionWelcome& welcome);
bool send_session_refusal(Connection& conn);
bool is_session_message(std::string_view raw);
// Returns None for a game message or a malformed session message; fills
// welcome (when given) for Welcome.
SessionMessage read_session_message(std::string_view raw, SessionWelcome* welcome);

// Assigns each admitted member a stable slot below the game's limit. A
// member keeps its slot while admitted and gets it back on return if it is
// still free. Admitting never moves or evicts another member.
class SlotTable {
public:
    explicit SlotTable(int slot_count = 0) { reset(slot_count); }

    void reset(int slot_count);
    int get_slot_count() const { return static_cast<int>(members_.size()); }
    int get_occupied_count() const;
    // The member's slot, or -1 when every slot is taken by someone else.
    int admit(const std::string& member_id);
    void release_slot(int slot);
    int find_slot(const std::string& member_id) const;
    // Empty for a free or out-of-range slot.
    const std::string& get_member(int slot) const;

private:
    struct Previous {
        std::string member_id;
        int slot = 0;
    };

    std::vector<std::string> members_;
    std::vector<Previous> previous_;
};

// The client's estimate of the server's current tick between snapshots:
// the last tick heard plus local ticks since, up to a limit.
class ServerTickEstimate {
public:
    static constexpr uint64_t kMaxTicksAhead = 12;

    void reset(uint64_t server_tick);
    void on_server_tick(uint64_t server_tick);
    void advance();

    uint64_t get_last() const { return last_; }
    uint64_t get_estimate() const { return last_ + since_; }

private:
    uint64_t last_ = 0;
    uint64_t since_ = 0;
};

// Keeps a client's inputs arriving just before the server needs them. An
// input's margin is how many ticks early it arrived: 0 is just in time,
// below 0 is too late to be used. The server reports margins; the client
// asks each tick how far to move its input clock.
//
// Late inputs move the clock ahead. Inputs that keep arriving early ease it
// back by holding it for a tick now and then. The margin is the worst seen
// over a while, so uneven arrival is already allowed for.
//
// Two rules keep it from slowing down and speeding up in turns: a small
// excess is left alone, and while driving, a lone late input moves the clock
// one tick. It takes several to show that the connection has slowed down.
class InputLead {
public:
    // The margin to settle at, and how much more is left alone.
    static constexpr int kTarget = 1;
    static constexpr int kSlack = 2;

    // What to steer for. By default every input should be on time, with
    // kTarget to spare, for simulations that can't use a late one. A game
    // that can, such as one that replays a lone character, may run closer
    // to the server and let some be late.
    struct Goal {
        double on_time = 1;    // the share of inputs that should have
        int margin = kTarget;  // at least this margin
    };

    enum class Pace {
        Moving,  // hold single ticks, spread out, so motion stays smooth
        Still,   // nothing is moving: change at once
        Fixed,   // a countdown is running: never hold, only catch up
    };

    InputLead() = default;
    explicit InputLead(Goal goal) : goal_(goal) {}

    // Starts over with inputs from `next_tick` on.
    void reset(uint64_t next_tick);
    // The server's report on the last `ticks` ticks: the input for
    // `input_tick` had the least to spare, and in `late_ticks` of them one
    // was too late. Inputs sent before the last change say nothing about the
    // lead now, and are ignored.
    // A goal below 100% on time needs a report for every input, not only for
    // the one with the least to spare.
    void on_arrival(uint64_t input_tick, int margin, int ticks = 1, int late_ticks = 1);
    // How many ticks the input clock moves this tick: 1, 0 to hold, or more
    // to catch up. `next_tick` is the next input's tick.
    int advance(uint64_t next_tick, Pace pace);

    // For measurements: ticks held, extra ticks run, and how often one was
    // followed by the other. reset() keeps them.
    struct Changes {
        int held = 0;
        int caught_up = 0;
        int reversals = 0;
    };
    const Changes& get_changes() const { return changes_; }

private:
    static constexpr int kWindow = 120;       // reported ticks to judge a margin by
    static constexpr int kStillWindow = 40;
    static constexpr int kMaxWindow = 960;
    static constexpr int kJump = 15;          // catch up further than this in one go
    // Late ticks that show a slower connection, and how long to wait for them.
    static constexpr int kLateReports = 3;
    static constexpr int kLateWait = 6;
    // For a goal below 100%: the latest inputs, enough of them that one slow
    // packet, with those held up behind it, is less than half.
    static constexpr int kRecent = 30;
    // And how many late ones it takes to tell what their share is.
    static constexpr int kLateSamples = 10;

    bool is_strict() const { return goal_.on_time >= 1; }
    int get_share_window() const;
    int get_margin_reached(size_t latest) const;
    void judge_share();
    void begin_window();
    void count_change(int ticks);

    Goal goal_;
    std::vector<int> margins_;  // in this window, for a goal below 100%
    uint64_t counts_from_ = 0;
    int worst_ = 0;
    int reports_ = 0;
    int late_reports_ = 0;
    int late_wait_ = 0;  // ticks since the first of them
    int window_ = kWindow;  // longer after easing back too far
    int catch_up_ = 0;
    int ease_ = 0;      // ticks still to hold
    int ease_gap_ = 0;  // ticks between two holds
    int ease_wait_ = 0;
    Changes changes_;
    int last_change_ = 0;
};

// Waits for slots to report ready (for example, loaded), but only until a
// deadline tick, so one slow device cannot hold up the others.
class ReadyGate {
public:
    void begin(const std::vector<int>& slots, uint64_t deadline_tick);
    void mark_ready(int slot);
    void drop_slot(int slot);

    bool is_ready(int slot) const;
    // Every slot is ready, or the deadline has been reached.
    bool is_settled(uint64_t tick) const;
    // Slots not yet ready; once settled, the ones that missed the deadline.
    std::vector<int> get_waiting_slots() const;
    uint64_t get_deadline_tick() const { return deadline_tick_; }

private:
    struct Entry {
        int slot = 0;
        bool ready = false;
    };

    std::vector<Entry> entries_;
    uint64_t deadline_tick_ = 0;
};

// The host's authoritative half of a networked match, supplied by a game.
class MatchServer {
public:
    virtual ~MatchServer() = default;
    // Takes over an admitted slot's channel and sends it the session
    // welcome before any game message. Replaces that slot's old channel.
    virtual bool add_client(int slot, std::unique_ptr<Connection> conn) = 0;
    // Names the member about to take `slot` in add_client, for games that
    // keep a member's result across a reconnect.
    virtual void set_member(int /*slot*/, const std::string& /*member_id*/) {}
    virtual bool is_client_connected(int slot) const = 0;
    virtual void step_tick() = 0;
};

// One device's half of a networked match, supplied by a game.
class MatchClient {
public:
    virtual ~MatchClient() = default;
    virtual void advance_tick(SceneTree& tree) = 0;
    // The host refused this client (for example, every slot was taken).
    virtual bool is_refused() const = 0;
};

// Host-side admission: maps members to slots, refuses joins when full and
// frees the slots of clients whose channel closed.
class MatchHost {
public:
    MatchHost(std::unique_ptr<MatchServer> server, int slot_count);

    // Returns the member's slot, or -1 after refusing it over conn.
    int admit(const std::string& member_id, std::unique_ptr<Connection> conn);
    // Steps the server, then frees the slots of disconnected clients.
    void step_tick();

    MatchServer& server() const { return *server_; }
    const SlotTable& slots() const { return slots_; }

private:
    std::unique_ptr<MatchServer> server_;
    SlotTable slots_;
};

// Drives one game's networked match on top of the room in
// SceneTree::server_session: the host runs a MatchHost and a local client
// over a virtual connection in slot 0; a joined device runs a client over
// its game channel. A host alone in the room plays solo.
class MultiplayerSession : public Node, public TickDriver {
public:
    MultiplayerSession(std::string name, std::string scene_path, int slot_count);

    void enter_match(SceneTree& tree);
    void leave_match(SceneTree& tree);
    // Leaves the match screen for the room's own next scene if it has one
    // waiting, else the Room screen, or Servers once the room is gone.
    void return_to_room(SceneTree& tree);

    bool is_active() const { return client_ != nullptr; }
    bool is_hosting() const { return host_ != nullptr; }
    MatchHost* host() const { return host_.get(); }
    MatchClient* match_client() const { return client_.get(); }
    const std::string& get_scene_path() const { return scene_path_; }
    int get_slot_count() const { return slot_count_; }

    void advance_input_tick(SceneTree& tree) final;

protected:
    // Returns nullptr if the match cannot start.
    virtual std::unique_ptr<MatchServer> create_server(const SceneTree& host_tree, int slot_count) = 0;
    virtual std::unique_ptr<MatchClient> create_client(std::unique_ptr<Connection> conn) = 0;
    virtual void on_match_entered(SceneTree&) {}
    virtual void on_match_left(SceneTree&) {}

private:
    std::string scene_path_;
    int slot_count_ = 0;
    std::unique_ptr<MatchHost> host_;
    std::unique_ptr<MatchClient> client_;
    bool returning_to_room_ = false;
};

}  // namespace pocket

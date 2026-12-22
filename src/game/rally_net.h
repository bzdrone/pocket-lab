#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "engine/net/connection.h"
#include "engine/node.h"
#include "engine/scene_tree.h"
#include "engine/state_buffer.h"
#include "features/multiplayer.h"
#include "features/rollback.h"
#include "games/time_to_spare/time_to_spare.h"

namespace pocket {

// Ticks between the host scheduling GO and GO itself: three full seconds of
// countdown at 60 Hz plus a second for the schedule to reach every driver.
constexpr uint64_t kRallyGoLead = 240;
// Ticks the host waits for starters to load before the grid goes without them.
constexpr uint64_t kRallyLoadDeadline = 600;
// Ticks ahead of the estimated server tick that a driver first stamps
// controls, until the host has reported how early they arrive.
constexpr uint64_t kRallyStartLead = 12;

// The host's authoritative rally stage: a world of its own with one car per
// connected slot. It schedules GO once the starters have loaded (or the
// loading deadline passes), steps every car from its driver's commands,
// resolves contact, validates checkpoints and finishes, and sends every
// driver a snapshot each tick.
class RallyServer : public MatchServer {
public:
    ~RallyServer() override;

    bool start(const SceneTree& host_tree, int slot_count);
    bool add_client(int slot, std::unique_ptr<Connection> conn) override;
    void set_member(int slot, const std::string& member_id) override;
    bool is_client_connected(int slot) const override;
    void step_tick() override;

    // The tick the next step_tick() runs.
    uint64_t get_tick() const;
    uint64_t get_go_tick() const;
    SceneTree& world() { return *world_; }
    RallyStage* stage() const;
    int get_stale_commands() const { return stale_commands_; }
    // Commands that came after their tick had run.
    int get_late_commands() const { return late_commands_; }

private:
    struct ClientSlot {
        int slot = 0;
        uint32_t occupant = 0;
        std::unique_ptr<Connection> conn;
        bool loaded = false;
        InputQueue inputs;
    };

    // A departed member's result, kept for their return.
    struct KeptResult {
        std::string member_id;
        RallyDriver driver;
        TyreKind tyre = TyreKind::Street;
        bool engine = false;
    };

    ClientSlot* find_client(int slot);
    void keep_result(int slot);
    void handle_message(ClientSlot& client, std::string_view raw);
    void settle_grid();
    void place_late_arrival(ClientSlot& client);
    void send_start(ClientSlot& client) const;
    void send_snapshot(ClientSlot& client, uint64_t tick);

    std::unique_ptr<SceneTree> world_;
    std::vector<ClientSlot> clients_;
    std::vector<std::string> members_ = std::vector<std::string>(RallyCar::kMaxSlots);
    std::vector<KeptResult> kept_;
    ReadyGate gate_;
    bool gate_started_ = false;
    bool grid_settled_ = false;
    uint32_t next_occupant_ = 1;
    int slot_count_ = 4;
    int stale_commands_ = 0;
    int late_commands_ = 0;
};

// One driver's view of a networked stage, the same for the host's own slot
// and for every peer. The kit's RollbackClient simulates every car up to the
// present. Rivals are expected to keep the controls the host last used.
class RallyClient : public MatchClient, private RollbackGame {
public:
    explicit RallyClient(std::unique_ptr<Connection> conn);
    ~RallyClient() override;

    void advance_tick(SceneTree& client_tree) override;
    bool is_refused() const override { return refused_; }

    bool is_welcomed() const { return welcomed_; }
    int get_local_slot() const { return local_slot_; }
    // The tick the cars are shown at: ahead of the host, just far enough for
    // this driver's commands to arrive in time.
    uint64_t get_present_tick() const { return rollback_.get_present_tick(); }
    uint64_t get_go_tick() const { return go_tick_; }
    const RollbackClient& get_rollback() const { return rollback_; }
    // Holds back the loaded report, as a slow device would.
    void hold_loading(bool hold) { hold_loading_ = hold; }

private:
    // A car as the newest snapshot has it.
    struct Racer {
        int slot = 0;
        StateBuffer state;
        RallyInput command;
    };

    void restore_snapshot(SceneTree& client_tree, uint64_t tick) override;
    void collect_bodies(SceneTree& client_tree, std::vector<RollbackBody*>& bodies) override;
    void apply_local_input(SceneTree& client_tree, StateBuffer& input) override;
    void send_input(uint64_t tick, const StateBuffer& input) override;
    InputLead::Pace get_pace(uint64_t next_tick) const override;

    void poll_network(SceneTree& client_tree);
    void handle_welcome(SceneTree& client_tree, const SessionWelcome& welcome);
    void handle_snapshot(SceneTree& client_tree, StateBuffer& in);

    std::unique_ptr<Connection> conn_;
    RollbackClient rollback_{*this};
    std::vector<Racer> racers_;  // by slot, the order the host steps them
    bool welcomed_ = false;
    bool refused_ = false;
    bool loaded_sent_ = false;
    bool hold_loading_ = false;
    bool racing_ = false;
    int local_slot_ = 0;
    int slot_count_ = 4;
    uint32_t occupant_ = 0;
    uint64_t go_tick_ = 0;
};

// Networked rally stages through the shared MultiplayerSession. Up to four
// drivers; solo and practice stay as they are.
class RallyNetSession : public MultiplayerSession {
public:
    static constexpr int kMaxDrivers = 4;

    RallyNetSession();

    RallyServer* server() const;
    RallyClient* client() const;

protected:
    std::unique_ptr<MatchServer> create_server(const SceneTree& host_tree, int slot_count) override;
    std::unique_ptr<MatchClient> create_client(std::unique_ptr<Connection> conn) override;
    void on_match_left(SceneTree& tree) override;
};

RallyNetSession* find_rally_net_session(SceneTree* tree);

}  // namespace pocket

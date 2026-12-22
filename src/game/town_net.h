#pragma once

#include <cstdint>
#include <deque>
#include <memory>
#include <vector>

#include "engine/net/connection.h"
#include "engine/node.h"
#include "engine/scene_tree.h"
#include "engine/state_buffer.h"
#include "features/multiplayer.h"
#include "features/rollback.h"
#include "features/vehicle_combat.h"
#include "game/town_replication.h"

namespace pocket {

// Ticks ahead of the estimated server tick that a player first stamps
// controls, until the host has reported how early they arrive.
constexpr uint64_t kTownStartLead = 12;

// Embedded dedicated Town Sweep server driving an authoritative world from
// connected clients' PlayerInput frames and emitting snapshots + events over
// per-slot Connections.
class TownServer : public MatchServer {
public:
    explicit TownServer(ReplicationOptions options = {});
    ~TownServer() override;

    bool start(const SceneTree& host_tree, int player_slots = 2);
    bool add_client(int slot, std::unique_ptr<Connection> conn) override;
    bool is_client_connected(int slot) const override;
    void step_tick() override;

    uint64_t get_tick() const { return tick_; }
    SceneTree& world() { return *world_; }
    const ReplicationStats& stats() const { return stats_; }
    size_t connected_client_count() const;
    // Commands that came after their tick had run.
    int get_late_commands() const { return late_commands_; }

private:
    struct Sender {
        int owner = 0;
        uint32_t id = 0;
        uint64_t sent = 0;
        double priority = 0;
        bool known = false;
    };

    struct Record {
        size_t offset = 0;
        size_t length = 0;
        int owner = 0;
        bool required = false;
        double priority = 0;
    };

    struct ClientSlot {
        int slot = 0;
        std::unique_ptr<Connection> conn;
        std::vector<Sender> senders;
        uint32_t next_id = 1;
        uint64_t credit = 0;
        uint64_t debt = 0;
        StateBuffer last_status;
        StateBuffer shots;
        uint16_t shot_count = 0;
        InputQueue inputs;
        uint64_t sent_tick = 0;  // of the last snapshot
        bool initial_sent = false;
    };

    void connect_arena_events();
    void reset_for_town_change();
    void send_welcome(ClientSlot& client) const;
    void send_join_catchup(ClientSlot& client) const;
    void broadcast_town_cleared(const TownResult& result);
    bool send_snapshot(ClientSlot& client, uint64_t tick);
    static uint32_t identity_for(const std::vector<Sender>& senders, int owner);

    ReplicationOptions options_;
    ReplicationStats stats_;
    std::unique_ptr<SceneTree> world_;
    std::vector<ClientSlot> clients_;
    size_t town_ = 0;
    size_t broadcasted_results_ = 0;
    uint64_t tick_ = 0;
    unsigned send_phase_ = 0;
    int player_slots_ = 2;
    int late_commands_ = 0;
};

// One player's view of a networked match, the same for the host's own slot
// and for a remote room member. The kit's RollbackClient simulates every
// vehicle up to the present: the teammate is expected to keep the controls
// the host last used, and enemies to follow the orders it last sent. Shells
// aren't simulated. The host's budget leaves vehicles out of snapshots.
class TownClient : public MatchClient, private RollbackGame {
public:
    explicit TownClient(std::unique_ptr<Connection> conn);
    ~TownClient() override;

    bool is_connected() const;
    bool is_welcomed() const { return welcomed_; }
    bool is_refused() const override { return refused_; }
    int get_local_slot() const { return local_slot_; }
    // The tick everything is shown at.
    uint64_t get_present_tick() const { return rollback_.get_present_tick(); }
    const RollbackClient& get_rollback() const { return rollback_; }
    // Vehicles the host has added and removed.
    int get_creates() const { return creates_; }
    int get_removes() const { return removes_; }
    // Snapshots that couldn't be read to the end.
    int get_bad_snapshots() const { return bad_snapshots_; }

    void advance_tick(SceneTree& client_tree) override;

private:
    struct Replica {
        uint32_t id = 0;
        ControlledVehicle* body = nullptr;
        CommandController* commands = nullptr;
        BotVehicleController* brain = nullptr;
        uint64_t received = 0;
        int received_health = 0;
        MovementIntent intent;
        Vec2 drawn{};  // where the last tick left it on screen
    };

    // A snapshot as it came, after its timing.
    struct Unread {
        uint64_t tick = 0;
        StateBuffer rest;
    };

    bool has_partial_snapshots() const override { return true; }
    void restore_snapshot(SceneTree& client_tree, uint64_t tick) override;
    void collect_bodies(SceneTree& client_tree, std::vector<RollbackBody*>& bodies) override;
    void apply_local_input(SceneTree& client_tree, StateBuffer& input) override;
    void send_input(uint64_t tick, const StateBuffer& input) override;
    InputLead::Pace get_pace(uint64_t next_tick) const override;

    void poll_network(SceneTree& client_tree);
    void handle_welcome(SceneTree& client_tree, const SessionWelcome& welcome);
    bool read_snapshot(SceneTree& client_tree, StateBuffer& in, uint64_t tick);
    bool read_record(SceneTree& client_tree, StateBuffer& in, uint64_t tick);
    bool read_shots(SceneTree& client_tree, StateBuffer& in);
    void forget_vehicles(SceneTree& client_tree);
    Replica* lookup(uint32_t id);
    bool is_local_vehicle(const ControlledVehicle& body) const;

    std::unique_ptr<Connection> conn_;
    RollbackClient rollback_{*this};
    std::vector<Replica> replicas_;  // in the order the host steps them
    std::deque<Unread> unread_;
    bool welcomed_ = false;
    bool refused_ = false;
    bool playing_ = false;
    int local_slot_ = 0;
    uint64_t settled_at_ = 0;  // until then the clock may change freely
    int creates_ = 0;
    int removes_ = 0;
    int bad_snapshots_ = 0;
};

// Networked Town Sweep matches through the shared MultiplayerSession, without
// modifying solo Town Sweep or the in-process TownSession experiment.
class TownNetSession : public MultiplayerSession {
public:
    TownNetSession();

    TownServer* server() const;
    TownClient* client() const;

protected:
    std::unique_ptr<MatchServer> create_server(const SceneTree& host_tree, int slot_count) override;
    std::unique_ptr<MatchClient> create_client(std::unique_ptr<Connection> conn) override;
    void on_match_entered(SceneTree& tree) override;
    void on_match_left(SceneTree& tree) override;

private:
    Node* cosmetic_node_ = nullptr;
    Node* slot_hud_node_ = nullptr;
};

TownNetSession* find_town_net_session(SceneTree* tree);

}  // namespace pocket

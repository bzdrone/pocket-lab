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
#include "features/vehicle_combat.h"
#include "game/town_replication.h"

namespace pocket {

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

    struct TimedInput {
        uint64_t client_tick = 0;
        PlayerInput input{};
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
        std::deque<TimedInput> input_queue;
        PlayerInput last_input{};
        uint64_t next_unacked_input_tick = 0;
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
};

// Unified predicting/rollback Town Sweep client driven over one Connection,
// identical for both the host's local slot and remote room members.
class TownClient : public MatchClient {
public:
    TownClient(std::unique_ptr<Connection> conn, ReplicationOptions options = {});
    ~TownClient() override;

    bool is_connected() const;
    bool is_welcomed() const { return welcomed_; }
    bool is_refused() const override { return refused_; }
    int get_local_slot() const { return local_slot_; }
    uint64_t get_last_server_tick() const { return server_tick_.get_last(); }
    const ReplicationStats& stats() const { return stats_; }

    void advance_tick(SceneTree& client_tree) override;

private:
    struct Replica {
        uint32_t id = 0;
        ControlledVehicle* body = nullptr;
        CommandController* commands = nullptr;
        BotVehicleController* brain = nullptr;
        StateBuffer latest;
        uint64_t received = 0;
        uint64_t through = 0;
        Vec2 received_position{};
        int received_health = 0;
        unsigned rate = 0;
        bool updated = false;
        PlayerInput input{};
        MovementIntent intent;
    };

    struct TimedInput {
        uint64_t client_tick = 0;
        PlayerInput input{};
    };

    void poll_network(SceneTree& client_tree);
    bool handle_snapshot(SceneTree& client_tree, StateBuffer& in);
    bool apply_record(SceneTree& client_tree, StateBuffer& in, uint64_t tick);
    void predict(SceneTree& client_tree);
    Replica* lookup(uint32_t id);
    bool is_local_vehicle(const ControlledVehicle& body) const;

    std::unique_ptr<Connection> conn_;
    ReplicationOptions options_;
    ReplicationStats stats_;
    std::vector<Replica> replicas_;
    std::deque<TimedInput> input_history_;
    bool welcomed_ = false;
    bool refused_ = false;
    bool reset_pending_ = false;
    int local_slot_ = 0;
    int player_slots_ = 2;
    ServerTickEstimate server_tick_;
    uint64_t next_input_tick_ = 0;
    uint64_t next_unacked_input_tick_ = 0;
    uint64_t local_acked_tick_ = 0;
    uint64_t local_predicted_through_ = 0;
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

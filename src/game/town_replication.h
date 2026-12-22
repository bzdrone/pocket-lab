#pragma once

#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "engine/scene_tree.h"
#include "engine/state_buffer.h"
#include "features/snapshot_buffer.h"
#include "features/vehicle_combat.h"

namespace pocket {

enum class PredictionPolicy { Full, Local, Distance, Reduced };

struct ReplicationOptions {
    PredictionPolicy policy = PredictionPolicy::Full;
    unsigned send_hz = 20;
    unsigned budget = 512;
    unsigned delay = 4;
    real_t radius = 240;
    bool rewind_all = false;
    bool use_intent = true;
    // Draw vehicles the client doesn't predict between received poses, this
    // many ticks behind the newest it can count on (0: two send intervals).
    bool interpolate = false;
    unsigned interp_delay = 0;
};

struct ReplicationStats {
    uint64_t packets = 0, bytes = 0, deferred = 0, creates = 0, removes = 0;
    uint64_t steps = 0, half_steps = 0, rewinds = 0, orders = 0;
    uint64_t views = 0, held_views = 0;  // drawn from received poses, and out of them
    size_t checkpoint_bytes = 0, peak_packet = 0;
    double worst_us = 0, worst_rollback_us = 0, save_us = 0, restore_us = 0, predict_us = 0;
};

// How fast corrections of predicted vehicles fade when drawn (see
// VisualSmoother): briskly for P1's own tank, which has to feel exact, and
// more gently for the others.
struct SmoothingOptions {
    bool on = false;
    real_t own_rate = 20;     // half gone in 35 ms
    real_t remote_rate = 10;  // half gone in 69 ms
};
void apply_smoothing(ControlledVehicle& body, const SmoothingOptions& options);

struct MovementIntent {
    bool valid = false;
    Vec2 goal{};
    int target = 0;
};

class TownSession;

// A server tick counts completed steps. An update for tick n is the
// starting state for input n. Only the receiver touches client objects.
class TownReplication {
public:
    explicit TownReplication(ReplicationOptions options) : options_(options) {}
    bool start(SceneTree& client, bool wingman);
    void advance(SceneTree& client, TownSession& session);
    // Chooses where each vehicle is drawn. Called every frame, also between
    // ticks. `present` ticks are complete. With a `render_tick`, predicted
    // vehicles are drawn between their last two ticks.
    void present(SceneTree& client, uint64_t present, std::optional<double> render_tick);
    // The server tick at which vehicles that aren't predicted are drawn.
    double get_view_tick() const { return view_tick_; }
    const ReplicationStats& stats() const { return stats_; }
    SceneTree& server() { return *server_; }
    unsigned delay() const { return options_.delay; }

private:
    struct Sender {
        int owner = 0;
        uint32_t id = 0;
        uint64_t sent = 0;
        double priority = 0;
        bool known = false;
    };
    struct Replica {
        uint32_t id = 0;
        ControlledVehicle* body = nullptr;
        CommandController* commands = nullptr;
        BotVehicleController* brain = nullptr;
        StateBuffer latest;
        uint64_t received = 0, through = 0;
        Vec2 received_position{};
        int received_health = 0;
        unsigned rate = 0;
        bool updated = false;
        PlayerInput input{};
        MovementIntent intent;
        SnapshotBuffer poses;
        VisualPose drawn_from{};  // last frame, before smoothing
        // How drawn_from was chosen: a change of view needs a glide.
        enum class View { None, Simulated, HalfRate, Snapshots } view = View::None;
    };
    struct Record {
        size_t offset, length;
        int owner;
        bool required;
        double priority;
    };
    bool send(SceneTree& client, uint64_t tick);
    bool receive(SceneTree& client, const StateBuffer& snapshot, const Record& record, uint64_t tick);
    void predict(SceneTree& client, uint64_t present, const SmoothingOptions& smoothing);
    Replica* lookup(uint32_t id);
    bool is_interpolated(const Replica& r) const { return options_.interpolate && r.rate == 0; }
    uint32_t identity(int owner) const;
    ReplicationOptions options_;
    ReplicationStats stats_;
    std::unique_ptr<SceneTree> server_;
    std::vector<Sender> senders_;
    std::vector<Replica> replicas_;
    uint32_t next_id_ = 1;
    std::deque<PlayerInput> history_;
    std::deque<MovementIntent> pending_orders_;
    MovementIntent agreed_order_;
    size_t town_ = 0;
    unsigned send_phase_ = 0;
    uint64_t lag_ = 0;  // most ticks a snapshot has arrived behind the present
    double view_tick_ = 0;
    uint64_t credit_ = 0, debt_ = 0;
    StateBuffer last_status_, shots_;
    unsigned shot_count_ = 0;
    bool started_ = false;

};

struct TownResult {
    uint32_t town_index = 0;
    std::string title;
    int points_earned = 0;
    double duration_seconds = 0;
    int p1_kills = 0;
    int p2_kills = 0;
};

// The tour owns the scene layout, HUD and initial objects in both worlds.
size_t town_index(SceneTree& tree);
bool enter_replica_town(SceneTree& tree, size_t index);
void apply_town_commands(SceneTree& tree, PlayerInput local, PlayerInput remote);
PlayerInput collect_town_slot_input(SceneTree& tree, int slot);
void save_town_status(SceneTree& server, StateBuffer& out);
bool apply_town_status(SceneTree& client, StateBuffer& in, bool silent_items = false);
const std::vector<TownResult>& town_results(const SceneTree& tree);
void record_town_result(SceneTree& tree, TownResult result);
void clear_town_results(SceneTree& tree);

struct TownCoopConfig : Node {
    int slots = 2;
    bool ai_wingman = false;
    explicit TownCoopConfig(int s = 2, bool ai = false)
        : Node("TownCoopConfig"), slots(s), ai_wingman(ai) {
        add_to_group("town_coop_config");
    }
};

}  // namespace pocket

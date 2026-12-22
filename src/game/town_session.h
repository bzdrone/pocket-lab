#pragma once

#include <array>
#include <cstdint>
#include <deque>

#include "engine/scene_tree.h"
#include "engine/state_buffer.h"
#include "features/vehicle_combat.h"
#include "game/town_replication.h"

namespace pocket {

// Local experiment: delay agreement, not input collection. No networking.
// One element in the queue is one local tick's inputs, P1 then P2.
enum class AgreedStep { Normal, Fixed, Jitter };
using TownInputs = std::array<PlayerInput, 2>;

// Replication keeps a separate server and predicts from delivered objects.
// With --predict, each local tick restores the agreed checkpoint, runs any
// newly agreed ticks, saves a checkpoint and predicts up to the present.
// P1's queued inputs are known locally; P2's are treated as unknown until
// agreed, so predicted ticks repeat its last agreed input.
class TownSession : public Node, public TickDriver {
public:
    TownSession(bool wingman, AgreedStep schedule, bool predict = false)
        : Node("TownSession"), wingman_(wingman), predict_(predict), schedule_(schedule) {
        add_to_group("town_session");
    }

    TownSession(bool wingman, AgreedStep schedule, ReplicationOptions options)
        : TownSession(wingman, schedule, true) { enable_replication(options); }
    void enable_replication(ReplicationOptions options) {
        replication_ = std::make_unique<TownReplication>(options);
    }
    // Draws corrections of predicted vehicles as a short glide. Presentation
    // only: the agreed and predicted simulations are the same either way.
    void set_smoothing(const SmoothingOptions& options) { smoothing_ = options; }
    // Draws predicted vehicles between their last two ticks, up to a tick
    // behind the present. Drawing only.
    void set_render_interpolation(bool on) { render_interpolation_ = on; }
    // The tick predicted vehicles are drawn at, when they are.
    double get_render_tick() const { return render_tick_; }
    TownReplication* replication() const { return replication_.get(); }
    bool has_wingman() const { return wingman_; }
    void advance_input_tick(SceneTree& tree) final;

    // Diagnostics for tests and measurements.
    uint64_t get_agreed_tick() const { return agreed_tick_; }
    size_t get_checkpoint_bytes() const { return checkpoint_.size(); }
    int get_restore_failures() const { return restore_failures_; }

protected:
    // P1, read against the tank as shown (predicted, when predicting).
    virtual PlayerInput collect_local();
    // P2, chosen by the wingman from the agreed world.
    virtual PlayerInput collect_remote();
    // The inputs a predicted tick uses, given P1's queued input.
    virtual TownInputs guess_inputs(const TownInputs& queued) const { return {queued[0], last_agreed_[1]}; }

    void _ready() override;
    void _process(double delta) override;
    void _exit_tree() override;

private:
    void place_vehicles();
    friend class TownReplication;
    std::unique_ptr<TownReplication> replication_;
    const Node* client_scene_ = nullptr;
    unsigned agreed_steps();
    void restore(SceneTree& tree);
    void reach_tick(SceneTree& tree, bool finished);

    bool wingman_;
    bool predict_;
    SmoothingOptions smoothing_;
    bool render_interpolation_ = false;
    double render_tick_ = 0;
    AgreedStep schedule_;
    std::deque<TownInputs> pending_;
    TownInputs last_agreed_{};
    unsigned phase_ = 0;
    uint64_t local_tick_ = 0;
    uint64_t agreed_tick_ = 0;
    uint64_t presented_through_ = 0;
    bool presented_any_ = false;
    StateBuffer checkpoint_;
    const Node* checkpoint_scene_ = nullptr;
    bool has_checkpoint_ = false;
    int restore_failures_ = 0;
};

}  // namespace pocket

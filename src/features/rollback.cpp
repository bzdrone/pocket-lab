#include "features/rollback.h"

#include <algorithm>

#include "engine/node.h"
#include "engine/scene_tree.h"

namespace pocket {

// --- SnapshotTiming ----------------------------------------------------------

void SnapshotTiming::write(StateBuffer& out) const {
    out.put(tick);
    out.put(arrival_tick);
    out.put(arrival_margin);
}

bool SnapshotTiming::read(StateBuffer& in) {
    in.get(tick);
    in.get(arrival_tick);
    in.get(arrival_margin);
    return in.ok();
}

// --- InputQueue --------------------------------------------------------------

bool InputQueue::add(uint64_t tick, const StateBuffer& input, uint64_t now) {
    const int64_t margin = std::clamp<int64_t>(static_cast<int64_t>(tick - now), -1000, 1000);
    if (arrival_tick_ == 0 || margin < arrival_margin_) {
        arrival_tick_ = tick;
        arrival_margin_ = static_cast<int16_t>(margin);
    }
    if (margin < 0) return false;
    if (!queue_.empty() && tick <= queue_.back().tick) return true;  // a duplicate
    if (queue_.size() >= kMaxQueued) queue_.pop_front();
    queue_.push_back({tick, input});
    return true;
}

StateBuffer* InputQueue::take(uint64_t now) {
    while (!queue_.empty() && queue_.front().tick <= now) {
        if (queue_.front().tick == now) {
            last_ = std::move(queue_.front().input);
            has_last_ = true;
        }
        queue_.pop_front();
    }
    last_.rewind();
    return has_last_ ? &last_ : nullptr;
}

void InputQueue::report_arrival(SnapshotTiming& timing) {
    timing.arrival_tick = arrival_tick_;
    timing.arrival_margin = arrival_margin_;
    arrival_tick_ = 0;
    arrival_margin_ = 0;
}

// --- RollbackClient ----------------------------------------------------------

void RollbackClient::reset(uint64_t server_tick, uint64_t lead) {
    server_tick_.reset(server_tick);
    next_tick_ = server_tick + lead;
    lead_.reset(next_tick_);
    history_.clear();
    snapshot_tick_ = server_tick;
    simulated_through_ = 0;
    has_snapshot_ = false;
    fresh_ = false;
}

bool RollbackClient::on_snapshot(const SnapshotTiming& timing) {
    if (timing.tick < snapshot_tick_ || (has_snapshot_ && timing.tick == snapshot_tick_)) return false;
    snapshot_tick_ = timing.tick;
    has_snapshot_ = true;
    fresh_ = true;
    server_tick_.on_server_tick(timing.tick);
    if (timing.arrival_tick != 0) lead_.on_arrival(timing.arrival_tick, timing.arrival_margin);
    return true;
}

void RollbackClient::advance(SceneTree& tree, const StateBuffer& input) {
    move_clock(input);
    if (has_snapshot_) simulate(tree);
}

void RollbackClient::move_clock(const StateBuffer& input) {
    server_tick_.advance();
    if (next_tick_ <= server_tick_.get_estimate()) {
        // This device stalled: the host has passed the tick already.
        next_tick_ = server_tick_.get_estimate() + 1;
        lead_.reset(next_tick_);
    }
    if (next_tick_ > snapshot_tick_ + kMaxPredictedTicks) return;  // the host has gone quiet
    const uint64_t end = next_tick_ + static_cast<uint64_t>(lead_.advance(next_tick_, game_.get_pace(next_tick_)));
    for (uint64_t tick = std::max(next_tick_, end - std::min(end, kMaxCatchUpInputs)); tick < end; ++tick) {
        game_.send_input(tick, input);
        history_.push_back({tick, input});
    }
    next_tick_ = end;
    // Keep the input in use at the snapshot: it holds across a gap.
    while (history_.size() > 1 && history_[1].tick <= snapshot_tick_ + 1) history_.pop_front();
}

void RollbackClient::simulate(SceneTree& tree) {
    const uint64_t present = get_present_tick();
    const double delta = tree.get_physics_delta();
    uint64_t done = simulated_through_;
    if (fresh_) {
        game_.restore_snapshot(tree);
        // Overlaps are found again at the restored positions, without signals.
        tree.physics_space().finish_corrections();
        done = snapshot_tick_;
        fresh_ = false;
        ++rollbacks_;
    }
    bodies_.clear();
    game_.collect_bodies(tree, bodies_);
    nodes_.clear();
    for (RollbackBody* body : bodies_) {
        nodes_.push_back(&body->get_rollback_node());
        body->smoother.decay(delta);
        body->smoother.reach(done, body->get_pose());
    }

    tree.present_tick = present;
    size_t next_input = 0;
    for (uint64_t tick = done + 1; tick <= present; ++tick) {
        // Across a gap the last input holds, as it does on the host.
        while (next_input < history_.size() && history_[next_input].tick <= tick) ++next_input;
        if (next_input > 0) {
            StateBuffer& input = history_[next_input - 1].input;
            input.rewind();
            game_.apply_local_input(tree, input);
        }
        game_.guess_controls(tree, tick);
        // Feedback plays on the first showing of the present tick only.
        const bool shown_before = tick <= simulated_through_;
        tree.tick_role = tick == present && !shown_before ? TickRole::Present : TickRole::Repredicted;
        tree.step_prediction_group(nodes_, tick, delta);
        for (RollbackBody* body : bodies_) body->smoother.reach(tick, body->get_pose());
        ++simulated_ticks_;
    }
    tree.tick_role = TickRole::Live;
    for (RollbackBody* body : bodies_) body->smoother.finish(std::max(done, present), body->get_pose());
    simulated_through_ = std::max({simulated_through_, done, present});
}

}  // namespace pocket

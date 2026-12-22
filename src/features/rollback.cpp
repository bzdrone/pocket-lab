#include "features/rollback.h"

#include <algorithm>
#include <iterator>

#include "engine/node.h"
#include "engine/scene_tree.h"

namespace pocket {

// --- SnapshotTiming ----------------------------------------------------------

void SnapshotTiming::write(StateBuffer& out) const {
    out.put(tick);
    out.put(arrival_tick);
    out.put(arrival_margin);
    out.put(late_ticks);
}

bool SnapshotTiming::read(StateBuffer& in) {
    in.get(tick);
    in.get(arrival_tick);
    in.get(arrival_margin);
    in.get(late_ticks);
    return in.ok();
}

// --- InputQueue --------------------------------------------------------------

bool InputQueue::add(uint64_t tick, const StateBuffer& input, uint64_t now) {
    const int64_t margin = std::clamp<int64_t>(static_cast<int64_t>(tick - now), -1000, 1000);
    if (arrival_tick_ == 0 || margin < arrival_margin_) {
        arrival_tick_ = tick;
        arrival_margin_ = static_cast<int16_t>(margin);
    }
    if (margin < 0) {
        if (late_at_ != now && late_ticks_ < UINT8_MAX) ++late_ticks_;
        late_at_ = now;
        if (late_ == Late::Drop || tick + kMaxShift < now) return false;
        if (has_last_ && tick <= last_tick_) return true;  // a duplicate
    }
    if (!queue_.empty() && tick <= queue_.back().tick) return true;  // a duplicate
    if (queue_.size() >= kMaxQueued) queue_.pop_front();
    queue_.push_back({tick, input});
    return true;
}

void InputQueue::use_front() {
    last_ = std::move(queue_.front().input);
    last_tick_ = queue_.front().tick;
    has_last_ = true;
    queue_.pop_front();
}

StateBuffer* InputQueue::take(uint64_t now) {
    if (late_ == Late::ApplyNext) {
        while (!queue_.empty() && queue_.front().tick + kMaxShift < now) queue_.pop_front();
        // Behind, and the front one is what was repeated in its place.
        while (queue_.size() > 1 && queue_[1].tick <= now && has_last_ && queue_.front().input.same_bytes(last_)) {
            use_front();
        }
        if (!queue_.empty() && queue_.front().tick <= now) use_front();
    } else {
        while (!queue_.empty() && queue_.front().tick < now) queue_.pop_front();
        if (!queue_.empty() && queue_.front().tick == now) use_front();
    }
    last_.rewind();
    return has_last_ ? &last_ : nullptr;
}

void InputQueue::report_arrival(SnapshotTiming& timing) {
    timing.arrival_tick = arrival_tick_;
    timing.arrival_margin = arrival_margin_;
    timing.late_ticks = late_ticks_;
    arrival_tick_ = 0;
    arrival_margin_ = 0;
    late_ticks_ = 0;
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
    unread_.clear();
    copy_.clear();
    copy_tick_ = server_tick;
}

bool RollbackClient::on_snapshot(const SnapshotTiming& timing) {
    if (timing.tick < snapshot_tick_ || (has_snapshot_ && timing.tick == snapshot_tick_)) return false;
    const int ticks = has_snapshot_ ? static_cast<int>(std::min<uint64_t>(timing.tick - snapshot_tick_, 60)) : 1;
    snapshot_tick_ = timing.tick;
    has_snapshot_ = true;
    fresh_ = true;
    server_tick_.on_server_tick(timing.tick);
    if (timing.arrival_tick != 0) lead_.on_arrival(timing.arrival_tick, timing.arrival_margin, ticks, timing.late_ticks);
    if (game_.has_partial_snapshots()) unread_.push_back(timing.tick);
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
}

void RollbackClient::collect(SceneTree& tree) {
    bodies_.clear();
    game_.collect_bodies(tree, bodies_);
    nodes_.clear();
    for (RollbackBody* body : bodies_) nodes_.push_back(&body->get_rollback_node());
}

// Simulates `tick` from the one before it.
void RollbackClient::step(SceneTree& tree, uint64_t tick, TickRole role) {
    // Across a gap the last input holds, as it does on the host.
    const auto after = std::find_if(history_.begin(), history_.end(), [tick](const Timed& t) { return t.tick > tick; });
    if (after != history_.begin()) {
        StateBuffer& input = std::prev(after)->input;
        input.rewind();
        game_.apply_local_input(tree, input);
    }
    game_.guess_controls(tree, tick);
    tree.tick_role = role;
    tree.step_prediction_group(nodes_, tick, tree.get_physics_delta());
    tree.tick_role = TickRole::Live;
    ++simulated_ticks_;
}

// Goes back to the newest snapshot. Overlaps are found again at restored
// positions, without signals.
void RollbackClient::restore(SceneTree& tree) {
    if (!game_.has_partial_snapshots()) {
        game_.restore_snapshot(tree, snapshot_tick_);
        tree.physics_space().finish_corrections();
        return;
    }
    for (Saved& saved : copy_) {
        saved.state.rewind();
        saved.body->load_state(saved.state);
    }
    tree.physics_space().finish_corrections();
    for (const uint64_t tick : unread_) {
        collect(tree);
        // After a long silence only the last stretch is worth simulating.
        const uint64_t from = std::max(copy_tick_, tick - std::min(tick, kMaxPredictedTicks));
        for (uint64_t t = from + 1; t <= tick; ++t) step(tree, t, TickRole::Repredicted);
        game_.restore_snapshot(tree, tick);
        tree.physics_space().finish_corrections();
        copy_tick_ = tick;
    }
    unread_.clear();
    collect(tree);
    copy_.resize(bodies_.size());
    for (size_t i = 0; i < bodies_.size(); ++i) {
        copy_[i].body = bodies_[i];
        copy_[i].state.clear();
        bodies_[i]->save_state(copy_[i].state);
    }
}

void RollbackClient::simulate(SceneTree& tree) {
    const uint64_t present = get_present_tick();
    const double delta = tree.get_physics_delta();
    tree.present_tick = present;
    uint64_t done = simulated_through_;
    if (fresh_) {
        restore(tree);
        done = snapshot_tick_;
        fresh_ = false;
        ++rollbacks_;
    }
    collect(tree);
    for (RollbackBody* body : bodies_) {
        body->smoother.decay(delta);
        body->smoother.reach(done, body->get_pose());
    }
    for (uint64_t tick = done + 1; tick <= present; ++tick) {
        // Feedback plays on the first showing of the present tick only.
        const bool shown_before = tick <= simulated_through_;
        step(tree, tick, tick == present && !shown_before ? TickRole::Present : TickRole::Repredicted);
        for (RollbackBody* body : bodies_) body->smoother.reach(tick, body->get_pose());
    }
    for (RollbackBody* body : bodies_) body->smoother.finish(std::max(done, present), body->get_pose());
    simulated_through_ = std::max({simulated_through_, done, present});
    // Keep the input in use at the snapshot: it holds across a gap.
    while (history_.size() > 1 && history_[1].tick <= snapshot_tick_ + 1) history_.pop_front();
}

}  // namespace pocket

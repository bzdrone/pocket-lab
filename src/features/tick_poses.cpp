#include "features/tick_poses.h"

#include <algorithm>

namespace pocket {

void TickPoses::reach(uint64_t tick, const VisualPose& pose, bool jumped) {
    const double at = static_cast<double>(tick);
    if (jumped) motion_ = {};
    // Two timelines that each start at a received pose are one real path.
    const bool follows = at > current_tick_ && (!ended_ || !predicted_);
    if (!ended_) stepped_ = true;
    if (jumped || !follows) {
        // Nothing comes before this pose on its timeline, so work back from
        // it at the last known speed.
        previous_ = advance(pose, motion_, -1);
        previous_tick_ = at - 1;
    } else {
        previous_ = current_;
        previous_tick_ = current_tick_;
        motion_ = advance({}, difference(pose, previous_), static_cast<real_t>(1 / (at - previous_tick_)));
    }
    current_ = pose;
    current_tick_ = at;
    ended_ = false;
}

void TickPoses::finish() {
    // Waiting at the same tick doesn't make a predicted pose a received one.
    predicted_ = stepped_ || (predicted_ && finished_tick_ == current_tick_);
    finished_tick_ = current_tick_;
    stepped_ = false;
    ended_ = true;
}

VisualPose TickPoses::sample(double tick) const {
    const double t = (tick - previous_tick_) / (current_tick_ - previous_tick_);
    return blend(previous_, current_, static_cast<real_t>(std::clamp(t, 0.0, 1.0)));
}

}  // namespace pocket

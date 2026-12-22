#include "features/visual_smoothing.h"

#include <cmath>

namespace pocket {
namespace {

constexpr real_t kPi = 3.14159265f;
// Below these an offset can't be seen, so it ends instead of fading forever.
constexpr real_t kPositionEpsilon = 0.05f;
constexpr real_t kHeadingEpsilon = 0.002f;

real_t wrap(real_t angle) { return std::remainder(angle, 2 * kPi); }

}  // namespace

VisualPose advance(const VisualPose& pose, const VisualPose& step, real_t t) {
    return {pose.position + step.position * t, pose.heading + step.heading * t,
            pose.turret_heading + step.turret_heading * t};
}

VisualPose difference(const VisualPose& to, const VisualPose& from) {
    return {to.position - from.position, wrap(to.heading - from.heading),
            wrap(to.turret_heading - from.turret_heading)};
}

VisualPose blend(const VisualPose& from, const VisualPose& to, real_t t) {
    return advance(from, difference(to, from), t);
}

void VisualSmoother::reach(uint64_t tick, const VisualPose& pose) {
    if (decay_rate <= 0) return;
    if (shown_.valid && !resolved_ && tick >= shown_.tick) {
        if (reached_.valid && tick > shown_.tick) {
            // A reduced-rate step jumped over the tick that was shown.
            const real_t t = static_cast<real_t>(shown_.tick - reached_.tick) / static_cast<real_t>(tick - reached_.tick);
            correct(shown_.pose, blend(reached_.pose, pose, t));
        } else if (tick > shown_.tick && !shown_.predicted) {
            // Both poses were received, so the difference is real motion.
            const VisualPose step = difference(pose, shown_.pose);
            motion_ = snapped_ ? VisualPose{} : advance({}, step, 1.0f / static_cast<real_t>(tick - shown_.tick));
            correct(pose, pose);
        } else {
            correct(advance(shown_.pose, motion_, static_cast<real_t>(tick - shown_.tick)), pose);
        }
    }
    if (reached_.valid && tick > reached_.tick) {
        stepped_ = true;
        const VisualPose step = difference(pose, reached_.pose);
        motion_ = snapped_ ? VisualPose{} : advance({}, step, 1.0f / static_cast<real_t>(tick - reached_.tick));
    }
    reached_ = {tick, pose, true};
}

void VisualSmoother::finish(uint64_t tick, const VisualPose& pose) {
    if (decay_rate <= 0) return;
    // A timeline that stops short of what was shown: the view stepped back.
    if (shown_.valid && !resolved_) correct(shown_.pose, pose);
    // Waiting at the same tick doesn't make a predicted pose a received one.
    const bool waited = shown_.valid && shown_.tick == tick && shown_.predicted;
    shown_ = {tick, pose, true, stepped_ || waited};
    stepped_ = false;
    reached_.valid = false;
    resolved_ = false;
    snapped_ = false;
}

void VisualSmoother::correct(const VisualPose& expected, const VisualPose& corrected) {
    resolved_ = true;
    last_correction_ = 0;
    if (snapped_) return;
    const VisualPose error = difference(expected, corrected);
    last_correction_ = error.position.length();
    add_offset(error);
}

void VisualSmoother::add_offset(const VisualPose& error) {
    offset_ = advance(offset_, error, 1);
    offset_.heading = wrap(offset_.heading);
    offset_.turret_heading = wrap(offset_.turret_heading);
    if (offset_.position.length() > snap_distance) offset_ = {};
}

void VisualSmoother::carry(const VisualPose& from, const VisualPose& to) {
    if (decay_rate > 0) add_offset(difference(from, to));
}

void VisualSmoother::stop_tracking() {
    shown_.valid = false;
    reached_.valid = false;
    snapped_ = false;
    last_correction_ = 0;
}

void VisualSmoother::snap() {
    offset_ = {};
    snapped_ = true;
}

void VisualSmoother::decay(double delta) {
    const real_t keep = std::exp(-decay_rate * static_cast<real_t>(delta));
    offset_.position = offset_.position * keep;
    offset_.heading *= keep;
    offset_.turret_heading *= keep;
    if (offset_.position.length() < kPositionEpsilon) offset_.position = {};
    if (std::fabs(offset_.heading) < kHeadingEpsilon) offset_.heading = 0;
    if (std::fabs(offset_.turret_heading) < kHeadingEpsilon) offset_.turret_heading = 0;
}

}  // namespace pocket

#pragma once

#include <cstdint>

#include "features/visual_smoothing.h"

namespace pocket {

// The last two poses of a simulated vehicle, so it can be drawn between
// ticks. Under rollback both come from the newest timeline: a correction is
// VisualSmoother's to hide, never blended across. Drawing only.
class TickPoses {
public:
    // The timeline has the vehicle at `pose` once `tick` ticks are complete.
    // Called in tick order. `jumped`: it moved there on purpose (a respawn).
    void reach(uint64_t tick, const VisualPose& pose, bool jumped);
    // What follows is a new timeline, which can start at an earlier tick.
    void finish();
    // The pose at `tick`, which can fall between ticks. Holds still outside
    // the last step.
    VisualPose sample(double tick) const;

private:
    VisualPose previous_;
    VisualPose current_;
    double previous_tick_ = -1;
    double current_tick_ = 0;
    VisualPose motion_;  // per tick, over the last step
    bool ended_ = true;
    bool stepped_ = false;     // this timeline has more than one pose
    bool predicted_ = true;    // the last timeline ended with a step
    double finished_tick_ = -1;
};

}  // namespace pocket

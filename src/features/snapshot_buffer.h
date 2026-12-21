#pragma once

#include <cstdint>
#include <deque>

#include "features/visual_smoothing.h"

namespace pocket {

// The poses received for a vehicle the client doesn't predict, by server
// tick. It is drawn a little in the past, between two poses that have both
// arrived, so it moves evenly instead of in snapshot steps. Drawing only:
// the simulated vehicle stays at its latest received pose.
class SnapshotBuffer {
public:
    // `jumped`: the vehicle moved on purpose since the last pose (a
    // respawn), so it is never drawn in between.
    void add(uint64_t tick, const VisualPose& pose, bool jumped);
    // The pose at `tick`, which can fall between ticks. Before the first
    // pose or after the last it holds still.
    VisualPose sample(double tick) const;
    bool empty() const { return samples_.empty(); }
    uint64_t get_newest_tick() const { return samples_.empty() ? 0 : samples_.back().tick; }

private:
    static constexpr size_t kMaxSamples = 64;  // over a second at 60 sends a second
    struct Sample {
        uint64_t tick = 0;
        VisualPose pose;
        bool jumped = false;
    };
    std::deque<Sample> samples_;
};

}  // namespace pocket

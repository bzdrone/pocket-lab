#pragma once

#include <cstdint>

#include "engine/math.h"

namespace pocket {

struct VisualPose {
    Vec2 position{};
    real_t heading = 0;
    real_t turret_heading = 0;
};

// `pose` moved on by `t` times `step`.
VisualPose advance(const VisualPose& pose, const VisualPose& step, real_t t);
// The step from `from` to `to`, turning the short way round.
VisualPose difference(const VisualPose& to, const VisualPose& from);
// `from` moved toward `to` by `t` (0 to 1), turning the short way round.
VisualPose blend(const VisualPose& from, const VisualPose& to, real_t t);

// Hides prediction corrections. When the simulation is corrected, the
// vehicle is still drawn where it was, and the difference fades out. Only
// drawing reads the offset: it is not simulation state, isn't saved and
// isn't traced.
//
// A correction is measured at one tick: the pose shown at the last present
// tick against the corrected timeline's pose at that same tick. Ordinary
// motion since then isn't an error, so it never builds up an offset. If the
// corrected timeline only starts later, the shown pose is first carried
// forward at its last speed. A shown pose that was received, not predicted,
// can't have been wrong.
class VisualSmoother {
public:
    // Share of the offset removed per second (exponential); 0 is off.
    real_t decay_rate = 0;
    // An offset longer than this is dropped, not glided.
    real_t snap_distance = 48;

    // The corrected timeline has the vehicle at `pose` once `tick` ticks
    // are complete. Called in tick order while re-predicting.
    void reach(uint64_t tick, const VisualPose& pose);
    // The timeline ends at `tick`, which is what will be drawn.
    void finish(uint64_t tick, const VisualPose& pose);
    // The vehicle moved on purpose (a respawn): show it there at once.
    void snap();
    // The vehicle is now drawn from another source: it was drawn at `from`
    // and would be at `to`. Glide across like a correction.
    void carry(const VisualPose& from, const VisualPose& to);
    // The vehicle isn't predicted for now. Forgets the timeline, so the next
    // prediction isn't compared with a stale one. The offset keeps fading.
    void stop_tracking();
    void decay(double delta);

    const VisualPose& get_offset() const { return offset_; }
    // How far the last correction moved the vehicle.
    real_t get_last_correction() const { return last_correction_; }

private:
    void add_offset(const VisualPose& error);
    void correct(const VisualPose& expected, const VisualPose& corrected);

    struct Sample {
        uint64_t tick = 0;
        VisualPose pose;
        bool valid = false;
        bool predicted = true;
    };

    VisualPose offset_;
    Sample shown_;    // drawn after the last finish()
    Sample reached_;  // the last pose of the timeline being rebuilt
    VisualPose motion_;  // per tick, over the last step
    bool stepped_ = false;  // this timeline has more than one pose
    bool resolved_ = false;
    bool snapped_ = false;
    real_t last_correction_ = 0;
};

}  // namespace pocket

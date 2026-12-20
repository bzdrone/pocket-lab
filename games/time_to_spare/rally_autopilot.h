#pragma once

#include "engine/node.h"
#include "features/navigation.h"

namespace pocket {

class RallyStage;

// Plays the local driver when the tree's autoplay is on, entering controls
// as a keyboard player would: it holds and releases the same actions a
// player uses, once a frame, and the stage reads them as it reads anyone's.
// The kit's PathFollower steers along points on the stage. In the Service
// Park it fits the next surface's tyre when it owns it or can afford it,
// then moves to READY and accepts; after the rally it returns to the room.
// It decides only from what this device shows, so a session recording
// plays it back as it ran.
class RallyAutopilot : public Node {
public:
    RallyAutopilot();

protected:
    void _process(double delta) override;

private:
    void drive(RallyStage& stage, double delta);
    void service(RallyStage& stage, double delta);
    void finish(RallyStage& stage, double delta);
    // Holds `action` for a few frames, then lets go for a few: a key tap.
    bool tap(const char* action);
    void hold(const char* action, bool down);
    void release_controls();

    PathFollower follower_;
    int path_stage_ = 0;        // the stage the path was planned on
    double phase_time_ = 0;     // time since the phase changed
    int last_phase_ = -1;
    const char* tapping_ = nullptr;
    int tap_frames_ = 0;
    double waited_ = 0;         // waiting for a purchase to show
    bool shopped_ = false;
};

}  // namespace pocket

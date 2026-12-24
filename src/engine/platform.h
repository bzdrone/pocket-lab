#pragma once

#include "engine/input.h"

namespace pocket {

class SceneTree;

// Everything device-specific: time, input and drawing. The engine and
// game never talk to a device directly. Implementations: headless (no
// window, scripted input); SDL3 to follow.
class Platform {
public:
    virtual ~Platform() = default;

    // Starts a frame: updates `input` and sets `elapsed` to the seconds
    // since the previous frame. Returns false when the program should stop.
    virtual bool begin_frame(Input& input, double& elapsed) = 0;

    // Draws and presents the frame.
    virtual void end_frame(SceneTree& tree) = 0;
};

// Runs one frame, or nothing while the scene's files are still downloading.
// Returns false when the platform or the tree asks to stop.
bool run_frame(Platform& platform, SceneTree& tree);

// Runs frames until the platform or the tree asks to stop. An optional
// callback can inspect a completed frame.
void run(Platform& platform, SceneTree& tree, void (*after_frame)(SceneTree&) = nullptr);

}  // namespace pocket

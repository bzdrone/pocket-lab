#pragma once

#include "engine/input.h"

namespace pocket {

// Presses a player's actions for an autopilot, the way a keyboard does:
// each is down or up, and changes only when it has to. Called once a frame.
class AutoKeys {
public:
    void hold(Input& input, const char* action, bool down) {
        if (input.is_action_pressed(action) != down) input.set_action_strength(action, down ? 1.0f : 0.0f);
    }

    // Holds `action` for a few frames, then lets go for a few. Returns false
    // when done; until then, keep calling it.
    bool tap(Input& input, const char* action) {
        ++tap_frames_;
        hold(input, action, tap_frames_ <= kTapFrames);
        if (tap_frames_ < 2 * kTapFrames) return true;
        tap_frames_ = 0;
        return false;
    }

    void forget_tap() { tap_frames_ = 0; }

private:
    static constexpr int kTapFrames = 6;  // about 100 ms down, then as long up
    int tap_frames_ = 0;
};

}  // namespace pocket

#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "engine/math.h"

namespace pocket {

enum class PointerKind { None, Mouse, Touch, Pen };

// The primary pointer: the mouse, the first finger down, or a pen.
// Positions are in game-screen pixels.
struct PointerState {
    PointerKind kind = PointerKind::None;
    bool down = false;
    Vec2 position{};
    real_t pressure = 0;  // 0 to 1; mouse and touch report 1 while down
    Vec2 tilt{};          // pen only: degrees, -90 to 90 on each axis
    bool eraser = false;  // pen only: the eraser end is in use
};

// Named input actions, as in Godot's Input ("move_left", "jump", ...).
// The platform layer sets action strengths; game nodes read them.
//
// "Just pressed" is measured per physics tick, not per rendered frame:
// it is true on the first tick after an action goes down. That keeps the
// simulation's view of input the same however many frames are drawn.
class Input {
public:
    void set_action_strength(std::string_view action, real_t strength);
    void press(std::string_view action) { set_action_strength(action, 1); }
    void release(std::string_view action) { set_action_strength(action, 0); }
    void release_all();

    real_t get_action_strength(std::string_view action) const;
    bool is_action_pressed(std::string_view action) const;
    bool is_action_just_pressed(std::string_view action) const;
    bool is_action_just_released(std::string_view action) const;
    // Strength of `positive` minus strength of `negative`, from -1 to 1.
    real_t get_axis(std::string_view negative, std::string_view positive) const;

    // Called by the SceneTree after each physics tick.
    void end_physics_tick();

    PointerState& pointer() { return pointer_; }
    const PointerState& pointer() const { return pointer_; }

private:
    PointerState pointer_;
    struct Action {
        std::string name;
        real_t strength = 0;
        real_t previous = 0;
    };
    const Action* find(std::string_view name) const;
    std::vector<Action> actions_;
};

}  // namespace pocket

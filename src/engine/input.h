#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "engine/math.h"

namespace pocket {

enum class InputDevice : uint8_t { KeyboardMouse, Gamepad, Touch, Pen };

enum class GamepadButton : uint8_t {
    South = 0,
    East,
    West,
    North,
    LeftShoulder,
    RightShoulder,
    Start,
    Back,
    DpadUp,
    DpadDown,
    DpadLeft,
    DpadRight,
    Guide,
    Count,
};

// Platform-neutral state for the active gamepad, updated by SDL2/SDL3.
struct GamepadState {
    bool connected = false;
    std::string name;
    std::string type;
    uint32_t buttons = 0;
    Vec2 left_stick{};
    Vec2 right_stick{};
    real_t left_trigger = 0;
    real_t right_trigger = 0;
    // Optional platform-reported labels for [South, East, West, North].
    std::string face_labels[4];

    bool is_pressed(GamepadButton button) const {
        const auto idx = static_cast<uint8_t>(button);
        if (idx >= static_cast<uint8_t>(GamepadButton::Count)) return false;
        return (buttons & (uint32_t{1} << idx)) != 0;
    }

    void set_button(GamepadButton button, bool down) {
        const auto idx = static_cast<uint8_t>(button);
        if (idx >= static_cast<uint8_t>(GamepadButton::Count)) return;
        const uint32_t bit = uint32_t{1} << idx;
        if (down) {
            buttons |= bit;
        } else {
            buttons &= ~bit;
        }
    }
};

enum class PointerKind { None, Mouse, Touch, Pen };

// The primary pointer: the mouse, the first finger down, or a pen.
// Positions are in game-screen pixels.
struct PointerState {
    PointerKind kind = PointerKind::None;
    bool down = false;
    Vec2 position{};
    real_t pressure = 0;  // 0 to 1; mouse and touch report 1 while down
    Vec2 tilt{};          // pen only: degrees, -90 to 90 on each axis
    bool cancelled = false;  // Contact ended without a release.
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

    // With --autoplay a bot plays until the player presses a game control on
    // a real device, and again once the player gives the controls back (the
    // window lost the keyboard). The two are kept apart, so neither holds or
    // releases the other's keys. Leaving, pausing and the debug view don't
    // take over: they are for watching, too.
    void set_device_strength(std::string_view action, real_t strength);  // from the platform
    void set_autopilot_strength(std::string_view action, real_t strength);
    void give_back_controls();
    bool has_autopilot() const { return has_autopilot_; }
    bool is_player_in_control() const { return player_in_control_; }

    real_t get_action_strength(std::string_view action) const;
    bool is_action_pressed(std::string_view action) const;
    bool is_action_just_pressed(std::string_view action) const;
    bool is_action_just_released(std::string_view action) const;
    // Strength of `positive` minus strength of `negative`, from -1 to 1.
    real_t get_axis(std::string_view negative, std::string_view positive) const;

    // Called by the SceneTree after each physics tick.
    void end_physics_tick();

    // Wheel movement in rows since the last physics tick, positive down.
    void add_scroll(real_t rows) { scroll_ += rows; }
    real_t get_scroll() const { return scroll_; }

    PointerState& pointer() { return pointer_; }
    const PointerState& pointer() const { return pointer_; }

    InputDevice active_device() const { return active_device_; }
    void set_active_device(InputDevice device) { active_device_ = device; }

    GamepadState& gamepad() { return gamepad_; }
    const GamepadState& gamepad() const { return gamepad_; }

private:
    InputDevice active_device_ = InputDevice::KeyboardMouse;
    GamepadState gamepad_;
    real_t scroll_ = 0;
    PointerState pointer_;
    struct Action {
        std::string name;
        real_t strength = 0;
        real_t previous = 0;
        real_t autopilot = 0;
    };
    const Action* find(std::string_view name) const;
    Action& find_or_add(std::string_view name);
    real_t get_strength(const Action& action) const;
    std::vector<Action> actions_;
    bool has_autopilot_ = false;
    bool player_in_control_ = false;
};

}  // namespace pocket

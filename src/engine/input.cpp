#include "engine/input.h"

#include <algorithm>

namespace pocket {
namespace {

bool takes_over(std::string_view action) {
    for (const std::string_view other : {"back", "ui_cancel", "pause", "debug_collisions"}) {
        if (action == other) return false;
    }
    return true;
}

}  // namespace

const Input::Action* Input::find(std::string_view name) const {
    for (const auto& a : actions_) {
        if (a.name == name) return &a;
    }
    return nullptr;
}

Input::Action& Input::find_or_add(std::string_view name) {
    for (auto& a : actions_) {
        if (a.name == name) return a;
    }
    return actions_.emplace_back(Action{std::string(name)});
}

real_t Input::get_strength(const Action& action) const {
    return player_in_control_ ? action.strength : std::max(action.strength, action.autopilot);
}

void Input::set_action_strength(std::string_view action, real_t strength) { find_or_add(action).strength = strength; }

void Input::set_device_strength(std::string_view action, real_t strength) {
    set_action_strength(action, strength);
    if (has_autopilot_ && strength > 0 && takes_over(action)) player_in_control_ = true;
}

void Input::set_autopilot_strength(std::string_view action, real_t strength) {
    find_or_add(action).autopilot = strength;
    has_autopilot_ = true;
}

void Input::give_back_controls() {
    if (!has_autopilot_) return;
    player_in_control_ = false;
    for (auto& a : actions_) a.strength = 0;  // a stick may still be held
}

void Input::release_all() {
    scroll_ = 0;
    for (auto& a : actions_) a.strength = a.autopilot = 0;
}

real_t Input::get_action_strength(std::string_view action) const {
    const Action* a = find(action);
    return a ? get_strength(*a) : 0;
}

bool Input::is_action_pressed(std::string_view action) const {
    return get_action_strength(action) > 0;
}

bool Input::is_action_just_pressed(std::string_view action) const {
    const Action* a = find(action);
    return a && get_strength(*a) > 0 && a->previous <= 0;
}

bool Input::is_action_just_released(std::string_view action) const {
    const Action* a = find(action);
    return a && get_strength(*a) <= 0 && a->previous > 0;
}

real_t Input::get_axis(std::string_view negative, std::string_view positive) const {
    return get_action_strength(positive) - get_action_strength(negative);
}

void Input::end_physics_tick() {
    scroll_ = 0;
    for (auto& a : actions_) a.previous = get_strength(a);
}

}  // namespace pocket

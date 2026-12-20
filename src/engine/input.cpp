#include "engine/input.h"

namespace pocket {

const Input::Action* Input::find(std::string_view name) const {
    for (const auto& a : actions_) {
        if (a.name == name) return &a;
    }
    return nullptr;
}

void Input::set_action_strength(std::string_view action, real_t strength) {
    for (auto& a : actions_) {
        if (a.name == action) {
            a.strength = strength;
            return;
        }
    }
    actions_.push_back({std::string(action), strength, 0});
}

void Input::release_all() {
    scroll_ = 0;
    for (auto& a : actions_) a.strength = 0;
}

real_t Input::get_action_strength(std::string_view action) const {
    const Action* a = find(action);
    return a ? a->strength : 0;
}

bool Input::is_action_pressed(std::string_view action) const {
    return get_action_strength(action) > 0;
}

bool Input::is_action_just_pressed(std::string_view action) const {
    const Action* a = find(action);
    return a && a->strength > 0 && a->previous <= 0;
}

bool Input::is_action_just_released(std::string_view action) const {
    const Action* a = find(action);
    return a && a->strength <= 0 && a->previous > 0;
}

real_t Input::get_axis(std::string_view negative, std::string_view positive) const {
    return get_action_strength(positive) - get_action_strength(negative);
}

void Input::end_physics_tick() {
    scroll_ = 0;
    for (auto& a : actions_) a.previous = a.strength;
}

}  // namespace pocket

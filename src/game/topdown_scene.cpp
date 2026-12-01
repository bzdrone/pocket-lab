// Node types for the top-down scene (scenes/topdown.scene): the tank and
// the streets.
//
// Tank controls. Keyboard: left/right turn, up/down drive. Pointer
// (mouse, pen or touch held down): the tank turns towards it and drives
// there.

#include <algorithm>
#include <cmath>

#include "engine/physics/character_body_2d.h"
#include "engine/scene_file.h"
#include "engine/scene_tree.h"
#include "engine/value.h"
#include "game/common.h"
#include "game/scenes.h"

namespace pocket {

namespace {

constexpr real_t kPi = 3.14159265f;

// The player's tank, in floating motion mode (no gravity, no floor).
// Give it a CollisionShape2D child (a circle, since collision ignores
// rotation). Properties: speed, turn_speed (rad/s).
class Tank : public CharacterBody2D {
public:
    Tank() : CharacterBody2D("Tank") {
        motion_mode = MotionMode::Floating;
        collision_layer = kLayerPlayer;
        collision_mask = kLayerWorld;
    }

    real_t speed = 140;
    real_t turn_speed = 3;

protected:
    void _ready() override { add_to_group("players"); }

    bool _set(std::string_view key, const Value& value) override {
        if (key == "speed") return value.get(&speed);
        if (key == "turn_speed") return value.get(&turn_speed);
        return CharacterBody2D::_set(key, value);
    }

    void _physics_process(double delta) override {
        const real_t dt = static_cast<real_t>(delta);
        SceneTree* tree = get_tree();
        const Input& input = tree->input();
        const PointerState& p = input.pointer();

        real_t turn = input.get_axis("move_left", "move_right");
        real_t drive = input.get_axis("move_down", "move_up");
        if (p.down) {
            // Steer towards the pointer and drive while it's ahead.
            Vec2 to = tree->screen_to_world(p.position) - position;
            if (to.length() > 12) {
                real_t want = std::atan2(to.y, to.x);
                real_t diff = std::remainder(want - rotation, 2 * kPi);
                turn = std::clamp(diff * 4, -1.0f, 1.0f);
                drive = std::cos(diff) > 0.7f ? 1.0f : 0.0f;
            }
        }
        rotation += turn * turn_speed * dt;
        velocity = Vec2{std::cos(rotation), std::sin(rotation)} * (drive * speed);
        move_and_slide();
    }

    void _draw(Canvas& canvas) override {
        // Local coordinates: the tank faces +x; rotation turns the drawing.
        canvas.fill_rect({-16, -14}, {32, 6}, Color{40, 50, 40, 255});  // tracks
        canvas.fill_rect({-16, 8}, {32, 6}, Color{40, 50, 40, 255});
        canvas.fill_rect({-14, -8}, {28, 16}, Color{90, 150, 90, 255});  // hull
        canvas.fill_rect({0, -2}, {22, 4}, Color{50, 70, 50, 255});      // barrel
        canvas.fill_circle({0, 0}, 7, Color{120, 190, 120, 255});        // turret
    }
};

// The road surface and the plaza fountain, for a 720×480 town.
class Streets : public Node2D {
public:
    Streets() : Node2D("Streets") {}

protected:
    void _draw(Canvas& canvas) override {
        canvas.fill_rect({0, 0}, {720, 480}, Color{70, 72, 80, 255});
        canvas.fill_circle({440, 240}, 24, Color{90, 110, 150, 255});
        canvas.fill_circle({440, 240}, 12, Color{150, 190, 230, 255});
    }
};

}  // namespace

void register_topdown_types(NodeRegistry& registry) {
    registry.add<Tank>("Tank");
    registry.add<Streets>("Streets");
}

}  // namespace pocket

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
#include "engine/sprite_2d.h"
#include "engine/value.h"
#include "game/common.h"
#include "game/scenes.h"

namespace pocket {

namespace {

constexpr real_t kPi = 3.14159265f;

// The player's tank, in floating motion mode (no gravity, no floor).
// Give it a CollisionShape2D child (a circle, since collision ignores
// rotation).
//
// The node itself stays unrotated: `heading` (radians, clockwise from
// facing right) is the direction it drives. Optional Sprite2D children
// named "Hull" and "Turret", on a pre-rotated sheet with a column per
// heading, show it: each frame's column follows the heading, its row stays
// as the scene set it, and the tank drives the way the sprites face (the
// heading rounded to the nearest column), so it never seems to slide.
// Without them, the tank draws placeholder shapes and drives at the exact
// heading.
// Properties: speed, turn_speed (rad/s), heading, heading_degrees.
class Tank : public CharacterBody2D {
public:
    Tank() : CharacterBody2D("Tank") {
        motion_mode = MotionMode::Floating;
        collision_layer = kLayerPlayer;
        collision_mask = kLayerWorld;
    }

    real_t speed = 140;
    real_t turn_speed = 3;
    real_t heading = 0;

protected:
    void _ready() override {
        add_to_group("players");
        hull_ = find_sprite("Hull");
        turret_ = find_sprite("Turret");
        update_sprites();
    }

    bool _set(std::string_view key, const Value& value) override {
        if (key == "speed") return value.get(&speed);
        if (key == "turn_speed") return value.get(&turn_speed);
        if (key == "heading") return value.get(&heading);
        if (key == "heading_degrees") {
            real_t degrees = 0;
            if (!value.get(&degrees)) return false;
            heading = degrees * kPi / 180;
            return true;
        }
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
                real_t diff = std::remainder(want - heading, 2 * kPi);
                turn = std::clamp(diff * 4, -1.0f, 1.0f);
                drive = std::cos(diff) > 0.7f ? 1.0f : 0.0f;
            }
        }
        heading = std::remainder(heading + turn * turn_speed * dt, 2 * kPi);
        // Drive the way the sprite faces, so the tank never seems to slide.
        real_t facing = shown_heading();
        velocity = Vec2{std::cos(facing), std::sin(facing)} * (drive * speed);
        move_and_slide();
    }

    void _process(double delta) override {
        (void)delta;
        update_sprites();
    }

    void _draw(Canvas& canvas) override {
        if (hull_) return;  // the sprites draw it
        // Placeholder: drawn facing the heading.
        Transform2D turned = canvas.get_transform() * Transform2D::from({}, heading, {1, 1});
        canvas.set_transform(turned);
        canvas.fill_rect({-16, -14}, {32, 6}, Color{40, 50, 40, 255});  // tracks
        canvas.fill_rect({-16, 8}, {32, 6}, Color{40, 50, 40, 255});
        canvas.fill_rect({-14, -8}, {28, 16}, Color{90, 150, 90, 255});  // hull
        canvas.fill_rect({0, -2}, {22, 4}, Color{50, 70, 50, 255});      // barrel
        canvas.fill_circle({0, 0}, 7, Color{120, 190, 120, 255});        // turret
    }

private:
    Sprite2D* find_sprite(const char* name) {
        Node* node = get_node(name);
        return node ? node->as_sprite2d() : nullptr;
    }

    // How many headings the sprite sheet has (0 without sprites: any).
    int sheet_headings() const { return hull_ ? hull_->hframes : 0; }

    // The sheet column nearest the heading.
    int heading_column(int columns) const {
        real_t turn = std::fmod(heading / (2 * kPi) + 1, 1.0f);
        return static_cast<int>(std::lround(turn * static_cast<real_t>(columns))) % columns;
    }

    // The heading the sprites show: the heading rounded to the nearest
    // column, or the heading itself without sprites.
    real_t shown_heading() const {
        int columns = sheet_headings();
        if (columns < 1) return heading;
        return static_cast<real_t>(heading_column(columns)) * 2 * kPi / static_cast<real_t>(columns);
    }

    void update_sprites() {
        for (Sprite2D* sprite : {hull_, turret_}) {
            if (sprite) sprite->set_frame_coords(heading_column(sprite->hframes), sprite->get_frame_row());
        }
    }

    Sprite2D* hull_ = nullptr;
    Sprite2D* turret_ = nullptr;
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

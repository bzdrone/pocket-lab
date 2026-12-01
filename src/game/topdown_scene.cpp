// Node types for the top-down scene (scenes/topdown.scene): vehicles (the
// player's tank and enemies) and the streets.
//
// Player controls. Keyboard: left/right turn, up/down drive. Pointer
// (mouse, pen or touch held down): the tank turns towards it and drives
// there.

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "engine/physics/area_2d.h"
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

// A top-down vehicle in floating motion mode (no gravity, no floor). Give
// it a CollisionShape2D child (a circle, since collision ignores rotation).
//
// The node itself stays unrotated: `heading` (radians, clockwise from
// facing right) turns smoothly. Optional Sprite2D children named "Hull"
// and "Turret", on a pre-rotated sheet with a column per heading, show it:
// each frame's column follows the heading, its row stays as the scene set
// it. The vehicle drives the way the sprites face (the heading rounded to
// the nearest column), so it never seems to slide. Without sprites it
// draws placeholder shapes and drives at the exact heading.
//
// Properties: speed, turn_speed (rad/s), heading, heading_degrees.
class Vehicle : public CharacterBody2D {
public:
    explicit Vehicle(std::string name) : CharacterBody2D(std::move(name)) {
        motion_mode = MotionMode::Floating;
    }

    real_t speed = 140;
    real_t turn_speed = 3;
    real_t heading = 0;

protected:
    void _ready() override {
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

    // Turns (-1 to 1, as a share of turn_speed) and drives (-1 to 1, as a
    // share of speed) for one tick.
    void steer(real_t turn, real_t drive, real_t dt) {
        heading = std::remainder(heading + turn * turn_speed * dt, 2 * kPi);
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
        Transform2D turned = canvas.get_transform() * Transform2D::from({}, heading, {1, 1});
        canvas.set_transform(turned);
        canvas.fill_rect({-16, -14}, {32, 6}, Color{40, 50, 40, 255});  // tracks
        canvas.fill_rect({-16, 8}, {32, 6}, Color{40, 50, 40, 255});
        canvas.fill_rect({-14, -8}, {28, 16}, Color{90, 150, 90, 255});  // hull
        canvas.fill_rect({0, -2}, {22, 4}, Color{50, 70, 50, 255});      // barrel
        canvas.fill_circle({0, 0}, 7, Color{120, 190, 120, 255});        // turret
    }

    // Tints both sprites (for flashing).
    void set_sprite_alpha(uint8_t alpha) {
        for (Sprite2D* sprite : {hull_, turret_}) {
            if (sprite) sprite->modulate.a = alpha;
        }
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

// The player's tank, driven by keys or the pointer. Enemies that touch it
// call hurt(): it loses a life, goes back to where it started, and can't
// be hurt again for a moment (it blinks meanwhile).
class Tank : public Vehicle {
public:
    Tank() : Vehicle("Tank") {
        collision_layer = kLayerPlayer;
        collision_mask = kLayerWorld;
    }

    static constexpr double kSafeSeconds = 1.5;

    void hurt() {
        if (safe_time_ > 0) return;
        if (GameState* state = find_game_state(get_tree())) state->lose_life();
        position = start_position_;
        heading = start_heading_;
        velocity = {};
        safe_time_ = kSafeSeconds;
    }

protected:
    void _ready() override {
        Vehicle::_ready();
        add_to_group("players");
        start_position_ = position;
        start_heading_ = heading;
    }

    void _physics_process(double delta) override {
        const real_t dt = static_cast<real_t>(delta);
        if (safe_time_ > 0) safe_time_ = std::max(0.0, safe_time_ - delta);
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
        steer(turn, drive, dt);
    }

    void _process(double delta) override {
        Vehicle::_process(delta);
        // Blink while safe.
        bool shown = safe_time_ <= 0 || static_cast<int>(safe_time_ * 10) % 2 == 0;
        set_sprite_alpha(shown ? 255 : 70);
    }

private:
    Vec2 start_position_{};
    real_t start_heading_ = 0;
    double safe_time_ = 0;
};

// An enemy vehicle that drives the roads. Every so often (or when it runs
// into something) it picks a new direction, north, south, east or west:
// when the player is within chase_range, half the time the one most
// towards the player; otherwise at random. It
// collides with walls and other enemies but passes through the player; a
// child Area2D named "Hitbox" hurts the player on contact.
//
// Properties (besides Vehicle's): seed, for repeatable choices;
// chase_range in pixels.
class Enemy : public Vehicle {
public:
    Enemy() : Vehicle("Enemy") {
        collision_layer = kLayerEnemy;
        collision_mask = kLayerWorld | kLayerEnemy;
        speed = 90;
        turn_speed = 4;
    }

protected:
    void _ready() override {
        Vehicle::_ready();
        target_heading_ = heading;
        Node* hitbox = get_node("Hitbox");
        CollisionObject2D* object = hitbox ? hitbox->as_collision_object() : nullptr;
        if (object && object->kind() == CollisionObject2D::Kind::Area) {
            static_cast<Area2D*>(object)->body_entered.connect([](Node2D* body) {
                if (body->is_in_group("players")) static_cast<Tank*>(body)->hurt();
            });
        }
    }

    bool _set(std::string_view key, const Value& value) override {
        if (key == "seed") return value.get(&rng_);
        if (key == "chase_range") return value.get(&chase_range_);
        return Vehicle::_set(key, value);
    }

    void _physics_process(double delta) override {
        const real_t dt = static_cast<real_t>(delta);
        decide_time_ -= delta;
        if (decide_time_ <= 0 || is_on_wall()) choose_direction();
        real_t diff = std::remainder(target_heading_ - heading, 2 * kPi);
        real_t turn = std::clamp(diff * 4, -1.0f, 1.0f);
        real_t drive = std::fabs(diff) < 0.3f ? 1.0f : 0.0f;  // turn on the spot first
        steer(turn, drive, dt);
    }

private:
    // A small deterministic generator (xorshift32).
    uint32_t next_random() {
        if (rng_ == 0) rng_ = 0x9e3779b9u;
        rng_ ^= rng_ << 13;
        rng_ ^= rng_ >> 17;
        rng_ ^= rng_ << 5;
        return rng_;
    }

    void choose_direction() {
        decide_time_ = 1.0 + static_cast<double>(next_random() % 1500) / 1000.0;  // 1 to 2.5 s
        real_t current = std::round(heading / (kPi / 2)) * (kPi / 2);
        real_t options[4] = {0, kPi / 2, kPi, -kPi / 2};
        // Never straight back, unless it has just hit something.
        auto allowed = [&](real_t h) {
            return is_on_wall() || std::fabs(std::remainder(h - current - kPi, 2 * kPi)) > 0.1f;
        };
        auto players = get_tree()->get_nodes_in_group("players");
        Vec2 to = players.empty() ? Vec2{} : players.front()->as_node2d()->position - position;
        bool near_player = !players.empty() && to.length() < chase_range_;
        if (near_player && next_random() % 2 == 0) {
            real_t best = -2;
            for (real_t h : options) {
                if (!allowed(h)) continue;
                real_t score = Vec2{std::cos(h), std::sin(h)}.dot(to.normalized());
                if (score > best) {
                    best = score;
                    target_heading_ = h;
                }
            }
            return;
        }
        for (int tries = 0; tries < 8; ++tries) {
            real_t h = options[next_random() % 4];
            if (allowed(h)) {
                target_heading_ = h;
                return;
            }
        }
    }

    uint32_t rng_ = 1;
    real_t chase_range_ = 260;
    real_t target_heading_ = 0;
    double decide_time_ = 0;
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
    registry.add<Enemy>("Enemy");
    registry.add<Streets>("Streets");
}

}  // namespace pocket

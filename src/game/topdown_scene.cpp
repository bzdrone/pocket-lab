// Node types for the top-down scene (scenes/topdown.scene): vehicles (the
// player's tank and enemies), their bullets and explosions, and the
// streets.
//
// Player controls. Keyboard: left/right turn, up/down drive, Space, Z or
// J fire. Pointer (mouse, pen or touch held down): the tank turns towards
// it, drives there and fires.

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "engine/physics/area_2d.h"
#include "engine/physics/character_body_2d.h"
#include "engine/physics/collision_shape_2d.h"
#include "engine/scene_file.h"
#include "engine/scene_tree.h"
#include "engine/sprite_2d.h"
#include "engine/value.h"
#include "game/common.h"
#include "game/scenes.h"

namespace pocket {

namespace {

constexpr real_t kPi = 3.14159265f;

Vec2 direction(real_t heading) { return {std::cos(heading), std::sin(heading)}; }

// A short-lived burst where a vehicle died, or a spark where a bullet hit.
class Explosion : public Node2D {
public:
    Explosion(Vec2 at, real_t size) : Node2D("Explosion"), size_(size) { position = at; }

protected:
    void _process(double delta) override {
        age_ += delta;
        if (age_ >= kLife) queue_free();
    }

    void _draw(Canvas& canvas) override {
        real_t t = static_cast<real_t>(std::min(age_ / kLife, 1.0));
        auto alpha = [t](real_t a) { return static_cast<uint8_t>(255 * a * (1 - t)); };
        canvas.fill_circle({}, size_ * (0.4f + 0.8f * t), Color{255, 120, 40, alpha(0.8f)});
        canvas.fill_circle({}, size_ * (0.25f + 0.4f * t), Color{255, 220, 120, alpha(1)});
        canvas.stroke_circle({}, size_ * (0.6f + 1.2f * t), Color{255, 200, 150, alpha(0.7f)});
    }

private:
    static constexpr double kLife = 0.5;
    real_t size_;
    double age_ = 0;
};

class Vehicle;

// A bullet or shell: an area that flies straight, damages the first
// vehicle it touches among `targets` (collision layers), and stops at
// walls. Created in code, not in scene files.
class Bullet : public Area2D {
public:
    Bullet(Vec2 at, Vec2 velocity, double life, int damage, uint32_t targets, bool from_player)
        : Area2D("Bullet"), velocity_(velocity), life_(life), damage_(damage), from_player_(from_player) {
        position = at;
        collision_layer = 0;  // nothing looks for bullets
        collision_mask = kLayerWorld | targets;
        add_child<CollisionShape2D>(Shape2D::circle(3));
    }

protected:
    void _ready() override;

    void _physics_process(double delta) override {
        position += velocity_ * static_cast<real_t>(delta);
        life_ -= delta;
        if (life_ <= 0) queue_free();
    }

    void _draw(Canvas& canvas) override {
        if (from_player_) {
            // A bright streak along its path.
            Vec2 back = velocity_.normalized() * -14.0f;
            canvas.draw_line(back, {}, Color{56, 200, 255, 120});
            canvas.fill_circle({}, 3, Color{160, 244, 255, 255});
        } else {
            canvas.fill_circle({}, 6, Color{255, 106, 42, 80});
            canvas.fill_circle({}, 3.5f, Color{255, 210, 122, 255});
        }
    }

private:
    Vec2 velocity_;
    double life_;
    int damage_;
    bool from_player_;
};

// A top-down vehicle in floating motion mode (no gravity, no floor). Give
// it a CollisionShape2D child (a circle, since collision ignores rotation).
//
// The node itself stays unrotated: `heading` (radians, clockwise from
// facing right) turns smoothly, and so does `turret_heading`. Optional
// Sprite2D children named "Hull" and "Turret", on a pre-rotated sheet with
// a column per heading, show them: each frame's column follows its
// heading, its row stays as the scene set it. The vehicle drives, and
// fires, the way the sprites face (the headings rounded to the nearest
// column), so it never seems to slide. Without sprites it draws
// placeholder shapes and uses the exact headings.
//
// Properties: speed, turn_speed (rad/s), heading, heading_degrees,
// max_health.
class Vehicle : public CharacterBody2D {
public:
    explicit Vehicle(std::string name) : CharacterBody2D(std::move(name)) {
        motion_mode = MotionMode::Floating;
    }

    real_t speed = 140;
    real_t turn_speed = 3;
    real_t heading = 0;
    real_t turret_heading = 0;
    int max_health = 1;
    int health = 1;

    virtual void take_damage(int amount) = 0;

protected:
    void _ready() override {
        add_to_group("vehicles");
        hull_ = find_sprite("Hull");
        turret_ = find_sprite("Turret");
        turret_heading = heading;
        health = max_health;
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
        if (key == "max_health") return value.get(&max_health) && max_health > 0;
        return CharacterBody2D::_set(key, value);
    }

    // Turns (-1 to 1, as a share of turn_speed) and drives (-1 to 1, as a
    // share of speed) for one tick.
    void steer(real_t turn, real_t drive, real_t dt) {
        heading = std::remainder(heading + turn * turn_speed * dt, 2 * kPi);
        velocity = direction(shown(heading)) * (drive * speed);
        move_and_slide();
    }

    // Fires along the turret's shown heading, from its muzzle.
    void fire(real_t muzzle, real_t bullet_speed, double life, int damage, uint32_t targets,
              bool from_player) {
        Vec2 dir = direction(shown(turret_heading));
        get_parent()->add_child<Bullet>(position + dir * muzzle, dir * bullet_speed, life, damage,
                                        targets, from_player);
    }

    void _process(double delta) override {
        flash_ = std::max(0.0, flash_ - delta);
        update_sprites();
        // A red tint just after a hit.
        set_sprite_tint(flash_ > 0 ? Color{255, 120, 120, tint_alpha()} : Color{255, 255, 255, tint_alpha()});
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

    // Sets the alpha the sprites are drawn with (for blinking).
    virtual uint8_t tint_alpha() const { return 255; }

    void start_flash() { flash_ = 0.12; }

    // Turns the vehicle's collision (body and any "Hitbox" area) on or off.
    void set_active(bool active) {
        for (CollisionShape2D* s : get_shapes()) s->disabled = !active;
        Node* hitbox = get_node("Hitbox");
        CollisionObject2D* object = hitbox ? hitbox->as_collision_object() : nullptr;
        if (object && object->kind() == CollisionObject2D::Kind::Area) {
            static_cast<Area2D*>(object)->monitoring = active;
            for (CollisionShape2D* s : object->get_shapes()) s->disabled = !active;
        }
    }

    // The heading rounded to the nearest sheet column (or as is, without sprites).
    real_t shown(real_t h) const {
        int columns = hull_ ? hull_->hframes : 0;
        if (columns < 1) return h;
        return static_cast<real_t>(column(h, columns)) * 2 * kPi / static_cast<real_t>(columns);
    }

private:
    Sprite2D* find_sprite(const char* name) {
        Node* node = get_node(name);
        return node ? node->as_sprite2d() : nullptr;
    }

    static int column(real_t h, int columns) {
        real_t turn = std::fmod(h / (2 * kPi) + 1, 1.0f);
        return static_cast<int>(std::lround(turn * static_cast<real_t>(columns))) % columns;
    }

    void update_sprites() {
        if (hull_) hull_->set_frame_coords(column(heading, hull_->hframes), hull_->get_frame_row());
        if (turret_) turret_->set_frame_coords(column(turret_heading, turret_->hframes), turret_->get_frame_row());
    }

    void set_sprite_tint(Color tint) {
        for (Sprite2D* sprite : {hull_, turret_}) {
            if (sprite) sprite->modulate = tint;
        }
    }

    Sprite2D* hull_ = nullptr;
    Sprite2D* turret_ = nullptr;
    double flash_ = 0;
};

void Bullet::_ready() {
    body_entered.connect([this](Node2D* body) {
        if (is_queued_for_deletion()) return;
        if (body->is_in_group("vehicles")) static_cast<Vehicle*>(body)->take_damage(damage_);
        get_parent()->add_child<Explosion>(position, 8.0f);
        queue_free();
    });
}

// The player's tank, driven by keys or the pointer, with its turret fixed
// forward. It has health; at zero it loses a life and goes back to where
// it started, at full health and safe for a moment (it blinks meanwhile).
// Properties (besides Vehicle's): reload (seconds between shots).
class Tank : public Vehicle {
public:
    Tank() : Vehicle("Tank") {
        collision_layer = kLayerPlayer;
        collision_mask = kLayerWorld;
        max_health = 100;
    }

    static constexpr double kRespawnSafe = 1.5;
    static constexpr double kHitSafe = 0.4;

    void take_damage(int amount) override {
        if (safe_time_ > 0) return;
        health -= amount;
        start_flash();
        safe_time_ = kHitSafe;
        if (health <= 0) {
            if (GameState* state = find_game_state(get_tree())) state->lose_life();
            get_parent()->add_child<Explosion>(position, 24.0f);
            position = start_position_;
            heading = start_heading_;
            velocity = {};
            health = max_health;
            safe_time_ = kRespawnSafe;
        }
        report_health();
    }

protected:
    void _ready() override {
        Vehicle::_ready();
        add_to_group("players");
        start_position_ = position;
        start_heading_ = heading;
        report_health();
    }

    bool _set(std::string_view key, const Value& value) override {
        if (key == "reload") return value.get(&reload_);
        return Vehicle::_set(key, value);
    }

    void _physics_process(double delta) override {
        const real_t dt = static_cast<real_t>(delta);
        if (const GameState* state = find_game_state(get_tree()); state && !state->is_playing()) return;
        safe_time_ = std::max(0.0, safe_time_ - delta);
        cooldown_ = std::max(0.0, cooldown_ - delta);
        SceneTree* tree = get_tree();
        const Input& input = tree->input();
        const PointerState& p = input.pointer();

        real_t turn = input.get_axis("move_left", "move_right");
        real_t drive = input.get_axis("move_down", "move_up");
        bool firing = input.is_action_pressed("fire");
        if (p.down) {
            // Steer towards the pointer, drive while it's ahead, and fire.
            firing = true;
            Vec2 to = tree->screen_to_world(p.position) - position;
            if (to.length() > 12) {
                real_t want = std::atan2(to.y, to.x);
                real_t diff = std::remainder(want - heading, 2 * kPi);
                turn = std::clamp(diff * 4, -1.0f, 1.0f);
                drive = std::cos(diff) > 0.7f ? 1.0f : 0.0f;
            }
        }
        steer(turn, drive, dt);
        turret_heading = heading;
        if (firing && cooldown_ <= 0) {
            fire(30, 520, 0.6, 1, kLayerEnemy, true);
            cooldown_ = reload_;
        }
    }

    uint8_t tint_alpha() const override {
        bool blink = safe_time_ > kHitSafe && static_cast<int>(safe_time_ * 10) % 2 == 1;
        return blink ? 70 : 255;
    }

private:
    void report_health() {
        if (GameState* state = find_game_state(get_tree())) {
            state->health = health;
            state->max_health = max_health;
        }
    }

    Vec2 start_position_{};
    real_t start_heading_ = 0;
    double safe_time_ = 0;
    double cooldown_ = 0;
    double reload_ = 0.34;
};

// An enemy vehicle that drives the roads. Every so often (or when it runs
// into something) it picks a new direction, north, south, east or west:
// when the player is within chase_range, half the time the one most
// towards the player; otherwise at random. Its turret turns towards the
// player and fires when lined up and within fire_range. It collides with
// walls and other enemies but passes through the player; a child Area2D
// named "Hitbox" damages the player on contact. It is in the "enemies"
// group (waves wait for that group to empty). Destroyed, it scores and
// explodes; then it's removed, or with respawn_seconds set, comes back
// where it started after that long.
//
// Properties (besides Vehicle's): seed (repeatable choices; derived from
// the start position if not given), chase_range,
// fire_range, reload, turret_turn_speed, score, shell_damage,
// contact_damage, respawn_seconds.
class Enemy : public Vehicle {
public:
    Enemy() : Vehicle("Enemy") {
        collision_layer = kLayerEnemy;
        collision_mask = kLayerWorld | kLayerEnemy;
        speed = 90;
        turn_speed = 4;
    }

    void take_damage(int amount) override {
        if (dead_) return;
        health -= amount;
        start_flash();
        if (health > 0) return;
        dead_ = true;
        if (GameState* state = find_game_state(get_tree())) state->score += score_;
        get_parent()->add_child<Explosion>(position, 24.0f);
        if (respawn_seconds_ <= 0) {
            queue_free();
            return;
        }
        respawn_time_ = respawn_seconds_;
        visible = false;
        set_active(false);
    }

protected:
    void _ready() override {
        Vehicle::_ready();
        add_to_group("enemies");
        if (!seeded_) {
            // No seed given: derive one from where it starts, so units from
            // the same scene file still choose differently.
            rng_ = static_cast<uint32_t>(position.x * 73.0f) * 2654435761u ^
                   static_cast<uint32_t>(position.y * 31.0f) * 40503u;
        }
        target_heading_ = heading;
        start_position_ = position;
        start_heading_ = heading;
        Node* hitbox = get_node("Hitbox");
        CollisionObject2D* object = hitbox ? hitbox->as_collision_object() : nullptr;
        if (object && object->kind() == CollisionObject2D::Kind::Area) {
            static_cast<Area2D*>(object)->body_entered.connect([this](Node2D* body) {
                if (body->is_in_group("players")) static_cast<Vehicle*>(body)->take_damage(contact_damage_);
            });
        }
    }

    bool _set(std::string_view key, const Value& value) override {
        if (key == "seed") return seeded_ = value.get(&rng_);
        if (key == "chase_range") return value.get(&chase_range_);
        if (key == "fire_range") return value.get(&fire_range_);
        if (key == "reload") return value.get(&reload_);
        if (key == "turret_turn_speed") return value.get(&turret_turn_speed_);
        if (key == "score") return value.get(&score_);
        if (key == "shell_damage") return value.get(&shell_damage_);
        if (key == "contact_damage") return value.get(&contact_damage_);
        if (key == "respawn_seconds") return value.get(&respawn_seconds_);
        return Vehicle::_set(key, value);
    }

    void _physics_process(double delta) override {
        const real_t dt = static_cast<real_t>(delta);
        if (const GameState* state = find_game_state(get_tree()); state && !state->is_playing()) return;
        if (dead_) {
            respawn_time_ -= delta;
            if (respawn_time_ <= 0) respawn();
            return;
        }
        decide_time_ -= delta;
        if (decide_time_ <= 0 || is_on_wall()) choose_direction();
        real_t diff = std::remainder(target_heading_ - heading, 2 * kPi);
        real_t turn = std::clamp(diff * 4, -1.0f, 1.0f);
        real_t drive = std::fabs(diff) < 0.3f ? 1.0f : 0.0f;  // turn on the spot first
        steer(turn, drive, dt);
        aim_and_fire(dt);
    }

    void _draw(Canvas& canvas) override {
        Vehicle::_draw(canvas);
        if (health >= max_health) return;
        // Health pips above a damaged enemy.
        const real_t w = 6;
        real_t total = static_cast<real_t>(max_health) * (w + 2) - 2;
        for (int k = 0; k < max_health; ++k) {
            Color c = k < health ? Color{255, 91, 74, 255} : Color{42, 21, 19, 255};
            canvas.fill_rect({-total / 2 + static_cast<real_t>(k) * (w + 2), -34}, {w, 4}, c);
        }
    }

private:
    void respawn() {
        dead_ = false;
        position = start_position_;
        heading = start_heading_;
        turret_heading = heading;
        target_heading_ = heading;
        health = max_health;
        visible = true;
        set_active(true);
    }

    void aim_and_fire(real_t dt) {
        cooldown_ = std::max(0.0, cooldown_ - static_cast<double>(dt));
        auto players = get_tree()->get_nodes_in_group("players");
        if (players.empty()) return;
        Vec2 to = players.front()->as_node2d()->position - position;
        real_t want = std::atan2(to.y, to.x);
        real_t diff = std::remainder(want - turret_heading, 2 * kPi);
        real_t step = turret_turn_speed_ * dt;
        turret_heading = std::remainder(turret_heading + std::clamp(diff, -step, step), 2 * kPi);
        bool lined_up = std::fabs(std::remainder(want - shown(turret_heading), 2 * kPi)) < 0.2f;
        if (lined_up && to.length() < fire_range_ && cooldown_ <= 0) {
            fire(26, 260, 1.2, shell_damage_, kLayerPlayer, false);
            cooldown_ = reload_;
        }
    }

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
                real_t score = direction(h).dot(to.normalized());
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
    bool seeded_ = false;
    real_t chase_range_ = 260;
    real_t fire_range_ = 260;
    double reload_ = 2;
    real_t turret_turn_speed_ = 2.5;
    int score_ = 100;
    int shell_damage_ = 20;
    int contact_damage_ = 34;
    real_t target_heading_ = 0;
    double decide_time_ = 0;
    double cooldown_ = 0;
    bool dead_ = false;
    double respawn_time_ = 0;
    double respawn_seconds_ = 0;
    Vec2 start_position_{};
    real_t start_heading_ = 0;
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

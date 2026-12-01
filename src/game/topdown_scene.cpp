// Node types for the top-down scene (scenes/topdown.scene): players and
// their controllers (human or bot), the vehicle bodies they control (the
// player's tank and enemies), bullets and explosions, and the streets.
//
// A Player has a controller and a body. The controller decides (from
// input or AI); the body moves, aims and fires. See DOMAIN.md, "Players,
// soldiers and vehicles".

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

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

// What a controller asks a vehicle to do with its hull for one tick:
// turn (-1 to 1, as a share of turn_speed) and drive (-1 to 1, as a share
// of speed).
struct Drive {
    real_t turn = 0;
    real_t drive = 0;
};

// One hit on a vehicle: how much, and who caused it (attacker id 0:
// unknown), for scoring and attribution.
struct Hit {
    int amount = 0;
    int attacker_id = 0;
    int attacker_team = -1;
    const char* cause = "";
};

// Decides what a vehicle does each physics tick, for a human (input) or a
// bot (AI). The vehicle calls it during its own tick: drive() before it
// moves, then aim_heading() and wants_fire() after it has moved and turned
// its turret. A controller is a child of a Player; it holds no physics.
class Controller : public Node {
public:
    explicit Controller(std::string name) : Node(std::move(name)) { add_to_group("controllers"); }

    // The vehicle it now controls (once, when the player is ready).
    virtual void possessed(Vehicle& vehicle) { (void)vehicle; }
    // The vehicle came back after being destroyed.
    virtual void respawned(Vehicle& vehicle) { (void)vehicle; }

    virtual Drive drive(Vehicle& vehicle, double delta) = 0;
    // Where the turret should turn to (vehicles with a fixed turret ignore it).
    virtual real_t aim_heading(Vehicle& vehicle);
    virtual bool wants_fire(Vehicle& vehicle) {
        (void)vehicle;
        return false;
    }
};

// A bullet or shell: an area that flies straight, damages the first
// vehicle it touches among `targets` (collision layers), and stops at
// walls. Created in code, not in scene files.
class Bullet : public Area2D {
public:
    Bullet(Vec2 at, Vec2 velocity, double life, Hit hit, uint32_t targets, bool bright)
        : Area2D("Bullet"), velocity_(velocity), life_(life), hit_(hit), bright_(bright) {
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
        if (bright_) {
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
    Hit hit_;
    bool bright_;
};

// The scene's root, where bullets and explosions go (a vehicle's parent
// may be its Player).
Node* world_of(Node* node) {
    Node* scene = node->get_tree() ? node->get_tree()->get_current_scene() : nullptr;
    return scene ? scene : node->get_parent();
}

// A top-down vehicle body in floating motion mode (no gravity, no floor).
// Give it a CollisionShape2D child (a circle, since collision ignores
// rotation). It does what its controller (set by its Player) asks and
// holds no input or AI code; without a controller it sits still.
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
// The turret turns towards the controller's aim at turret_turn_speed;
// with turret_turn_speed 0 it stays fixed forward. The gun fires when the
// controller wants and it has reloaded.
//
// Properties: speed, turn_speed (rad/s), heading, heading_degrees,
// max_health, turret_turn_speed (rad/s), reload (seconds), shell_damage.
class Vehicle : public CharacterBody2D {
public:
    explicit Vehicle(std::string name) : CharacterBody2D(std::move(name)) {
        motion_mode = MotionMode::Floating;
    }

    real_t speed = 140;
    real_t turn_speed = 3;
    real_t heading = 0;
    real_t turret_heading = 0;
    real_t turret_turn_speed = 0;
    int max_health = 1;
    int health = 1;

    // The team and player (id and name) controlling it.
    int team = 0;
    int owner_id = 0;
    std::string owner_name;

    virtual void take_damage(const Hit& hit) = 0;
    // Whether opponents should aim at it now (not while destroyed).
    virtual bool is_targetable() const { return true; }

    // Taken over by a player: its controller, id, name and team. The
    // team sets its collision layers: on its team's layer, blocked by the
    // world and its teammates, passing through opponents (as Town Sweep
    // has always played); a "Hitbox" area looks for opponents.
    void possess(Controller* controller, int id, std::string name, int player_team) {
        owner_id = id;
        owner_name = std::move(name);
        set_team(player_team);
        controller_ = controller;
        if (controller_) controller_->possessed(*this);
    }

    void set_team(int t) {
        team = t;
        collision_layer = team_layer(team);
        collision_mask = kLayerWorld | team_layer(team);
        Node* hitbox = get_node("Hitbox");
        if (CollisionObject2D* object = hitbox ? hitbox->as_collision_object() : nullptr) {
            object->collision_mask = opponent_layers(team);
        }
    }

    // The nearest opponent it could target, or nullptr.
    Vehicle* nearest_opponent();

    // The heading rounded to the nearest sheet column (or as is, without sprites).
    real_t shown(real_t h) const {
        int columns = hull_ ? hull_->hframes : 0;
        if (columns < 1) return h;
        return static_cast<real_t>(column(h, columns)) * 2 * kPi / static_cast<real_t>(columns);
    }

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
        if (key == "turret_turn_speed") return value.get(&turret_turn_speed);
        if (key == "reload") return value.get(&reload_);
        if (key == "shell_damage") return value.get(&shell_damage_);
        return CharacterBody2D::_set(key, value);
    }

    // One tick: the body's own bookkeeping, then the controller's driving,
    // the turret and the gun.
    void _physics_process(double delta) override {
        const real_t dt = static_cast<real_t>(delta);
        if (!match_playing(get_tree())) return;
        if (!tick_body(delta)) return;
        Drive d = controller_ ? controller_->drive(*this, delta) : Drive{};
        steer(d.turn, d.drive, dt);
        cooldown_ = std::max(0.0, cooldown_ - static_cast<double>(dt));
        if (turret_turn_speed <= 0) {
            turret_heading = heading;
        } else if (controller_) {
            real_t diff = std::remainder(controller_->aim_heading(*this) - turret_heading, 2 * kPi);
            real_t step = turret_turn_speed * dt;
            turret_heading = std::remainder(turret_heading + std::clamp(diff, -step, step), 2 * kPi);
        }
        if (controller_ && cooldown_ <= 0 && controller_->wants_fire(*this)) {
            Vec2 dir = direction(shown(turret_heading));
            Hit hit{shell_damage_, owner_id, team, "shell"};
            world_of(this)->add_child<Bullet>(position + dir * muzzle_, dir * shell_speed_, shell_life_, hit,
                                              opponent_layers(team), bright_shells_);
            cooldown_ = reload_;
        }
    }

    // The body's own per-tick work before the controller acts; false to
    // skip the rest of the tick (for example while destroyed).
    virtual bool tick_body(double delta) {
        (void)delta;
        return true;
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

    Controller* controller() const { return controller_; }

    // Tells the scene's Events this vehicle was destroyed by `hit`.
    void report_destroyed(const Hit& hit, int points) {
        Events* events = find_events(get_tree());
        if (!events) return;
        UnitDestroyed e;
        e.victim = owner_name.empty() ? get_name() : owner_name;
        e.victim_team = team;
        e.points = points;
        e.attacker_id = hit.attacker_id;
        e.attacker_team = hit.attacker_team;
        e.cause = hit.cause;
        e.position = position;
        events->unit_destroyed.emit(e);
    }

    // The gun (set by each vehicle type; reload and shell_damage are also
    // properties). Shells hit the vehicle's opponents.
    real_t muzzle_ = 30;
    real_t shell_speed_ = 520;
    double shell_life_ = 0.6;
    int shell_damage_ = 1;
    bool bright_shells_ = false;
    double reload_ = 1;

private:
    // Turns (-1 to 1, as a share of turn_speed) and drives (-1 to 1, as a
    // share of speed) for one tick.
    void steer(real_t turn, real_t drive, real_t dt) {
        heading = std::remainder(heading + turn * turn_speed * dt, 2 * kPi);
        velocity = direction(shown(heading)) * (drive * speed);
        move_and_slide();
    }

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

    Controller* controller_ = nullptr;
    Sprite2D* hull_ = nullptr;
    Sprite2D* turret_ = nullptr;
    double flash_ = 0;
    double cooldown_ = 0;
};

real_t Controller::aim_heading(Vehicle& vehicle) { return vehicle.turret_heading; }

Vehicle* Vehicle::nearest_opponent() {
    Vehicle* best = nullptr;
    real_t best_distance = 0;
    for (Node* n : get_tree()->get_nodes_in_group("vehicles")) {
        auto* other = static_cast<Vehicle*>(n);
        if (other == this || other->team == team || !other->is_targetable()) continue;
        real_t d = (other->position - position).length();
        if (!best || d < best_distance) {
            best = other;
            best_distance = d;
        }
    }
    return best;
}

void Bullet::_ready() {
    body_entered.connect([this](Node2D* body) {
        if (is_queued_for_deletion()) return;
        if (body->is_in_group("vehicles")) static_cast<Vehicle*>(body)->take_damage(hit_);
        get_parent()->add_child<Explosion>(position, 8.0f);
        queue_free();
    });
}

// The player's tank body (team 0 by default; its player sets the team),
// with its turret fixed forward. It has health;
// at zero it loses a life and goes back to where it started, at full
// health and safe for a moment (it blinks meanwhile). Its controller is
// normally a HumanController. Properties: Vehicle's.
class Tank : public Vehicle {
public:
    Tank() : Vehicle("Tank") {
        set_team(0);
        max_health = 100;
        muzzle_ = 30;
        shell_speed_ = 520;
        shell_life_ = 0.6;
        shell_damage_ = 1;
        bright_shells_ = true;
        reload_ = 0.34;
    }

    static constexpr double kRespawnSafe = 1.5;
    static constexpr double kHitSafe = 0.4;

    void take_damage(const Hit& hit) override {
        if (safe_time_ > 0) return;
        health -= hit.amount;
        start_flash();
        safe_time_ = kHitSafe;
        if (health <= 0) {
            report_destroyed(hit, 0);
            if (Lives* lives = find_lives(get_tree())) lives->lose_life();
            world_of(this)->add_child<Explosion>(position, 24.0f);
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

    bool tick_body(double delta) override {
        safe_time_ = std::max(0.0, safe_time_ - delta);
        return true;
    }

    uint8_t tint_alpha() const override {
        bool blink = safe_time_ > kHitSafe && static_cast<int>(safe_time_ * 10) % 2 == 1;
        return blink ? 70 : 255;
    }

private:
    void report_health() {
        if (PlayerHealth* readout = find_player_health(get_tree())) {
            readout->health = health;
            readout->max_health = max_health;
        }
    }

    Vec2 start_position_{};
    real_t start_heading_ = 0;
    double safe_time_ = 0;
};

// An enemy vehicle body (team 1 by default; its player sets the team). It
// collides with walls and teammates but passes through opponents; a child
// Area2D named "Hitbox" damages opponents on contact. It is in the "enemies" group (waves wait for that
// group to empty). Destroyed, it scores and explodes; then it's removed,
// or with respawn_seconds set, comes back where it started after that
// long. Damaged, it shows health pips. Its controller is normally a
// BotController.
//
// Properties (besides Vehicle's): score, contact_damage, respawn_seconds.
class Enemy : public Vehicle {
public:
    Enemy() : Vehicle("Enemy") {
        set_team(1);
        speed = 90;
        turn_speed = 4;
        turret_turn_speed = 2.5;
        muzzle_ = 26;
        shell_speed_ = 260;
        shell_life_ = 1.2;
        shell_damage_ = 20;
        bright_shells_ = false;
        reload_ = 2;
    }

    void take_damage(const Hit& hit) override {
        if (dead_) return;
        health -= hit.amount;
        start_flash();
        if (health > 0) return;
        dead_ = true;
        report_destroyed(hit, score_);
        world_of(this)->add_child<Explosion>(position, 24.0f);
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
        start_position_ = position;
        start_heading_ = heading;
        Node* hitbox = get_node("Hitbox");
        CollisionObject2D* object = hitbox ? hitbox->as_collision_object() : nullptr;
        if (object && object->kind() == CollisionObject2D::Kind::Area) {
            // The hitbox looks only for opponents (see set_team).
            static_cast<Area2D*>(object)->body_entered.connect([this](Node2D* body) {
                if (!body->is_in_group("vehicles")) return;
                auto* other = static_cast<Vehicle*>(body);
                if (other->team != team) other->take_damage(Hit{contact_damage_, owner_id, team, "ram"});
            });
        }
    }

    bool _set(std::string_view key, const Value& value) override {
        if (key == "score") return value.get(&score_);
        if (key == "contact_damage") return value.get(&contact_damage_);
        if (key == "respawn_seconds") return value.get(&respawn_seconds_);
        return Vehicle::_set(key, value);
    }

    bool is_targetable() const override { return !dead_; }

    bool tick_body(double delta) override {
        if (!dead_) return true;
        respawn_time_ -= delta;
        if (respawn_time_ <= 0) respawn();
        return false;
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
        health = max_health;
        visible = true;
        set_active(true);
        if (controller()) controller()->respawned(*this);
    }

    int score_ = 100;
    int contact_damage_ = 34;
    bool dead_ = false;
    double respawn_time_ = 0;
    double respawn_seconds_ = 0;
    Vec2 start_position_{};
    real_t start_heading_ = 0;
};

// A human at this device. Keyboard: left/right turn, up/down drive, Space,
// Z or J fire. Pointer (mouse, pen or touch held down): the vehicle turns
// towards it, drives there and fires.
class HumanController : public Controller {
public:
    HumanController() : Controller("HumanController") {}

    Drive drive(Vehicle& vehicle, double delta) override {
        (void)delta;
        SceneTree* tree = get_tree();
        const Input& input = tree->input();
        const PointerState& p = input.pointer();
        Drive d;
        d.turn = input.get_axis("move_left", "move_right");
        d.drive = input.get_axis("move_down", "move_up");
        firing_ = input.is_action_pressed("fire");
        if (p.down) {
            // Steer towards the pointer, drive while it's ahead, and fire.
            firing_ = true;
            Vec2 to = tree->screen_to_world(p.position) - vehicle.position;
            if (to.length() > 12) {
                real_t want = std::atan2(to.y, to.x);
                real_t diff = std::remainder(want - vehicle.heading, 2 * kPi);
                d.turn = std::clamp(diff * 4, -1.0f, 1.0f);
                d.drive = std::cos(diff) > 0.7f ? 1.0f : 0.0f;
            }
        }
        return d;
    }

    bool wants_fire(Vehicle& vehicle) override {
        (void)vehicle;
        return firing_;
    }

private:
    bool firing_ = false;
};

// A bot that drives the roads. Every so often (or when its vehicle runs
// into something) it picks a new direction, north, south, east or west:
// when the nearest opponent is within chase_range, half the time the one
// most towards it; otherwise at random. It aims at the nearest opponent
// and fires when the turret is lined up and it is within fire_range.
//
// Properties: seed (repeatable choices; derived from the vehicle's start
// position if not given), chase_range, fire_range.
class BotController : public Controller {
public:
    BotController() : Controller("BotController") {}

    void possessed(Vehicle& vehicle) override {
        if (!seeded_) {
            // No seed given: derive one from where it starts, so units from
            // the same scene file still choose differently.
            rng_ = static_cast<uint32_t>(vehicle.position.x * 73.0f) * 2654435761u ^
                   static_cast<uint32_t>(vehicle.position.y * 31.0f) * 40503u;
        }
        target_heading_ = vehicle.heading;
    }

    void respawned(Vehicle& vehicle) override { target_heading_ = vehicle.heading; }

    Drive drive(Vehicle& vehicle, double delta) override {
        decide_time_ -= delta;
        if (decide_time_ <= 0 || vehicle.is_on_wall()) choose_direction(vehicle);
        real_t diff = std::remainder(target_heading_ - vehicle.heading, 2 * kPi);
        Drive d;
        d.turn = std::clamp(diff * 4, -1.0f, 1.0f);
        d.drive = std::fabs(diff) < 0.3f ? 1.0f : 0.0f;  // turn on the spot first
        return d;
    }

    real_t aim_heading(Vehicle& vehicle) override {
        Node2D* player = vehicle.nearest_opponent();
        if (!player) return vehicle.turret_heading;
        Vec2 to = player->position - vehicle.position;
        return std::atan2(to.y, to.x);
    }

    bool wants_fire(Vehicle& vehicle) override {
        Node2D* player = vehicle.nearest_opponent();
        if (!player) return false;
        Vec2 to = player->position - vehicle.position;
        real_t want = std::atan2(to.y, to.x);
        bool lined_up = std::fabs(std::remainder(want - vehicle.shown(vehicle.turret_heading), 2 * kPi)) < 0.2f;
        return lined_up && to.length() < fire_range_;
    }

protected:
    bool _set(std::string_view key, const Value& value) override {
        if (key == "seed") return seeded_ = value.get(&rng_);
        if (key == "chase_range") return value.get(&chase_range_);
        if (key == "fire_range") return value.get(&fire_range_);
        return Controller::_set(key, value);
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

    void choose_direction(Vehicle& vehicle) {
        decide_time_ = 1.0 + static_cast<double>(next_random() % 1500) / 1000.0;  // 1 to 2.5 s
        real_t current = std::round(vehicle.heading / (kPi / 2)) * (kPi / 2);
        real_t options[4] = {0, kPi / 2, kPi, -kPi / 2};
        // Never straight back, unless it has just hit something.
        auto allowed = [&](real_t h) {
            return vehicle.is_on_wall() || std::fabs(std::remainder(h - current - kPi, 2 * kPi)) > 0.1f;
        };
        Node2D* player = vehicle.nearest_opponent();
        Vec2 to = player ? player->position - vehicle.position : Vec2{};
        bool near_player = player && to.length() < chase_range_;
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
    real_t target_heading_ = 0;
    double decide_time_ = 0;
};

// A participant in the match, human or bot, lasting while it has something
// to control. Children: one Controller and the body it controls (today a
// vehicle; the first Node2D child). When ready it hands the body to the
// controller and gives it the player's team (property `team`, 0 to 3)
// and id; it keeps its own score of what it destroys. It passes `position` and `heading_degrees` set on it to its
// body, so a unit scene whose root is a Player can be placed by a Spawn.
// Once its body is gone (destroyed for good), it removes itself.
class Player : public Node {
public:
    Player() : Node("Player"), id_(next_id_++) { add_to_group("participants"); }

    int id() const { return id_; }
    int team = 0;
    // Points for the units this player destroyed (from Events).
    int score = 0;

protected:
    void _ready() override {
        Controller* controller = nullptr;
        for (int i = 0; i < get_child_count(); ++i) {
            Node* child = get_child(i);
            if (!controller && child->is_in_group("controllers")) controller = static_cast<Controller*>(child);
        }
        Node2D* body = find_body();
        if (body) body_name_ = body->get_name();
        if (body && body->is_in_group("vehicles")) {
            static_cast<Vehicle*>(body)->possess(controller, id_, get_name(), team);
        }
        if (Events* events = find_events(get_tree())) {
            connection_ = events->unit_destroyed.connect([this](const UnitDestroyed& e) {
                if (e.attacker_id == id_) score += e.points;
            });
        }
    }

    void _exit_tree() override {
        if (Events* events = find_events(get_tree()); events && connection_) {
            events->unit_destroyed.disconnect(connection_);
        }
        connection_ = 0;
    }

    void _physics_process(double delta) override {
        (void)delta;
        if (!body_name_.empty() && !get_node(body_name_) && !is_queued_for_deletion()) queue_free();
    }

    bool _set(std::string_view key, const Value& value) override {
        if (key == "position" || key == "heading_degrees") {
            Node2D* body = find_body();
            return body && body->set(key, value);
        }
        if (key == "team") return value.get(&team) && team >= 0 && team < kMaxTeams;
        return Node::_set(key, value);
    }

private:
    Node2D* find_body() const {
        for (int i = 0; i < get_child_count(); ++i) {
            if (Node2D* n = get_child(i)->as_node2d()) return n;
        }
        return nullptr;
    }

    static inline int next_id_ = 1;
    int id_;
    int connection_ = 0;
    std::string body_name_;
};

// --- Waves (Town Sweep) ------------------------------------------------

// Waves of enemies, as Wave children each holding Spawn children. A wave
// starts once the one before is cleared (no node in the "enemies" group
// is left), after `gap` seconds; clearing the last wave wins the game.
// Properties: first_delay, gap (seconds).
class Waves : public HudStatus {
public:
    Waves() : HudStatus("Waves") {}

    // The current wave (1-based; 0 before the first) and how many there are.
    int wave = 0;
    int wave_count() const { return static_cast<int>(waves_.size()); }

    std::string hud_text() const override { return status("WAVE"); }
    std::string summary_text() const override { return status("wave"); }

protected:
    void _ready() override;
    void _physics_process(double delta) override;
    bool _set(std::string_view key, const Value& value) override;

private:
    std::string status(const char* label) const {
        if (wave_count() == 0) return {};
        char text[32];
        std::snprintf(text, sizeof text, "%s %d/%d", label, wave, wave_count());
        return text;
    }

    void start_wave(int index);

    std::vector<Node*> waves_;
    int current_ = -1;
    double timer_ = 0;
    double first_delay_ = 1.5;
    double gap_ = 2;
    double wave_time_ = 0;
    bool spawning_ = false;
};

// One wave: its Spawn children. Has no properties of its own.
class Wave : public Node {
public:
    Wave() : Node("Wave") { add_to_group("wave"); }
};

// Where and when a wave brings in a unit: `scene` (a unit scene file) is
// instanced at this node's position after `delay` seconds from the
// wave's start, facing `heading_degrees`. A warning marker shows there
// first. Properties: scene, delay, heading_degrees.
class Spawn : public Node2D {
public:
    Spawn() : Node2D("Spawn") { add_to_group("spawn"); }

    std::string scene;
    double delay = 0;
    real_t heading_degrees = 0;

protected:
    bool _set(std::string_view key, const Value& value) override;
};

// Blinks where a unit is about to arrive, then brings it in.
class SpawnMarker : public Node2D {
public:
    SpawnMarker(Vec2 at, std::string scene, real_t heading_degrees)
        : Node2D("SpawnMarker"), scene_(std::move(scene)), heading_degrees_(heading_degrees) {
        position = at;
        add_to_group("enemies");  // the wave isn't clear while one is coming
    }

    static constexpr double kWarning = 0.9;

protected:
    void _physics_process(double delta) override {
        age_ += delta;
        if (age_ < kWarning || is_queued_for_deletion()) return;
        SceneError error;
        std::unique_ptr<Node> unit = get_tree()->instantiate(scene_, &error);
        if (!unit) {
            std::fprintf(stderr, "%s\n", error.to_string().c_str());
        } else {
            unit->set("position", Value::of(position));
            unit->set("heading_degrees", Value::of(heading_degrees_));
            get_parent()->add_child(std::move(unit));
        }
        queue_free();
    }

    void _draw(Canvas& canvas) override {
        bool on = static_cast<int>(age_ * 8) % 2 == 0;
        real_t r = 10 + 14 * static_cast<real_t>(age_ / kWarning);
        canvas.stroke_circle({}, r, Color{255, 120, 80, static_cast<uint8_t>(on ? 230 : 90)});
        canvas.stroke_circle({}, r * 0.6f, Color{255, 200, 120, static_cast<uint8_t>(on ? 160 : 60)});
    }

private:
    std::string scene_;
    real_t heading_degrees_;
    double age_ = 0;
};

bool Spawn::_set(std::string_view key, const Value& value) {
    if (key == "scene") return value.get(&scene);
    if (key == "delay") return value.get(&delay);
    if (key == "heading_degrees") return value.get(&heading_degrees);
    return Node2D::_set(key, value);
}

bool Waves::_set(std::string_view key, const Value& value) {
    if (key == "first_delay") return value.get(&first_delay_);
    if (key == "gap") return value.get(&gap_);
    return Node::_set(key, value);
}

void Waves::_ready() {
    for (int i = 0; i < get_child_count(); ++i) {
        if (get_child(i)->is_in_group("wave")) waves_.push_back(get_child(i));
    }
    timer_ = first_delay_;
}

void Waves::start_wave(int index) {
    current_ = index;
    wave_time_ = 0;
    spawning_ = true;
    wave = index + 1;
    if (Match* match = find_match(get_tree())) {
        char text[32];
        std::snprintf(text, sizeof text, "WAVE %d", index + 1);
        match->announce(text, 1.5);
    }
}

void Waves::_physics_process(double delta) {
    Match* match = find_match(get_tree());
    if (match && !match->is_playing()) return;
    if (spawning_) {
        // Bring in this wave's units as their delays come up.
        double before = wave_time_;
        wave_time_ += delta;
        bool more = false;
        Node* this_wave = waves_[static_cast<size_t>(current_)];
        for (int i = 0; i < this_wave->get_child_count(); ++i) {
            Node* child = this_wave->get_child(i);
            if (!child->is_in_group("spawn")) continue;
            auto* spawn = static_cast<Spawn*>(child);
            if (spawn->delay >= before && spawn->delay < wave_time_) {
                get_parent()->add_child<SpawnMarker>(spawn->position, spawn->scene, spawn->heading_degrees);
            }
            if (spawn->delay >= wave_time_) more = true;
        }
        spawning_ = more;
        return;
    }
    // Between waves: wait for the field to clear, then the gap.
    if (!get_tree()->get_nodes_in_group("enemies").empty()) {
        timer_ = current_ < 0 ? timer_ : gap_;
        if (current_ >= 0) return;
    }
    timer_ -= delta;
    if (timer_ > 0) return;
    if (current_ + 1 < static_cast<int>(waves_.size())) {
        start_wave(current_ + 1);
    } else if (match && current_ >= 0) {
        match->win();
    }
}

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
    registry.add<Player>("Player");
    registry.add<HumanController>("HumanController");
    registry.add<BotController>("BotController");
    registry.add<Streets>("Streets");
    registry.add<Waves>("Waves");
    registry.add<Wave>("Wave");
    registry.add<Spawn>("Spawn");
}

}  // namespace pocket

// Vehicle combat node types: players and
// their controllers (human or bot), the vehicle bodies they control (the
// player's tank and enemies), bullets and explosions.
//
// A Player has a controller and a body. The controller decides (from
// input or AI); the body moves, aims and fires. See docs/PLE-DOMAIN.md,
// "Players, soldiers and vehicles".

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

#include "engine/physics/area_2d.h"
#include "engine/physics/character_body_2d.h"
#include "engine/physics/collision_shape_2d.h"
#include "engine/scene_file.h"
#include "engine/scene_tree.h"
#include "engine/sprite_2d.h"
#include "engine/trace.h"
#include "engine/value.h"
#include "game/common.h"
#include "features/vehicle_combat.h"

namespace pocket {

namespace {

constexpr real_t kPi = 3.14159265f;
constexpr double kFlashSeconds = 0.12;

// A bot with a fixed gun.
constexpr real_t kShellRadius = 3;
constexpr real_t kHitWidth = 18;  // how far off centre a shell still hits
constexpr real_t kCloseInRange = 200;
constexpr real_t kAmbushSeconds = 1.0f;  // how far ahead it looks
constexpr real_t kStayPut = 0.35f;       // seconds
constexpr real_t kBackOffRange = 130;
// A correction can move a hit by a few ticks. Within this many, about as
// long as the flash lasts, it counts as the same hit.
constexpr uint64_t kHitTickSlack = 6;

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

// A shell in flight, real or cosmetic.
void draw_shell(Canvas& canvas, Vec2 velocity, bool bright) {
    if (bright) {
        // A bright streak along its path.
        Vec2 back = velocity.normalized() * -14.0f;
        canvas.draw_line(back, {}, Color{56, 200, 255, 120});
        canvas.fill_circle({}, 3, Color{160, 244, 255, 255});
    } else {
        canvas.fill_circle({}, 6, Color{255, 106, 42, 80});
        canvas.fill_circle({}, 3.5f, Color{255, 210, 122, 255});
    }
}

// One hit on a vehicle: how much, who caused it (attacker id 0:
// unknown), and which weapon fired it, for scoring and attribution.
struct Hit {
    int amount = 0;
    int attacker_id = 0;
    int attacker_team = -1;
    const char* cause = "";
    std::string weapon_id;
};

// A bullet or shell: an area that flies straight, damages the first
// vehicle it touches among `targets` (collision layers), and stops at
// walls. Created in code, not in scene files.
class Bullet : public Area2D {
public:
    Bullet(Vec2 at, Vec2 velocity, double life, Hit hit, uint32_t targets, bool bright)
        : Area2D("Bullet"), velocity_(velocity), life_(life), hit_(std::move(hit)), bright_(bright) {
        position = at;
        collision_layer = 0;  // nothing looks for bullets
        collision_mask = kLayerWorld | targets;
        add_child<CollisionShape2D>(Shape2D::circle(3));
    }

protected:
    void _ready() override;

    void _physics_process(double delta) override {
        if (spent_) return;
        position += velocity_ * static_cast<real_t>(delta);
        life_ -= delta;
        if (life_ <= 0) retire();
    }

    void _draw(Canvas& canvas) override {
        if (get_tree()->cosmetic_root) return;  // its cosmetic shell shows it
        draw_shell(canvas, velocity_, bright_);
    }

    void _save_state(StateBuffer& out) const override {
        Area2D::_save_state(out);
        out.put(life_);
        out.put(spent_);
    }

    void _load_state(StateBuffer& in) override {
        Area2D::_load_state(in);
        in.get(life_);
        in.get(spent_);
    }

    // An agreed tick removes it; a predicted tick only marks it spent.
    void retire() {
        if (!get_tree()->is_predicting()) {
            queue_free();
            return;
        }
        spent_ = true;
        monitoring = false;
        visible = false;
    }

private:
    Vec2 velocity_;
    double life_;
    bool spent_ = false;
    Hit hit_;
    bool bright_;
};

// Keep effects in the same arena as the vehicle when a game nests arenas
// inside a larger scene. Standalone scenes use their current scene root.
Node* world_of(Node* node) {
    for (Node* parent = node->get_parent(); parent; parent = parent->get_parent()) {
        if (parent->is_in_group("vehicle_world")) return parent;
    }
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
// a column per heading, show them: each shows the nearest column, turned
// by the remainder so it faces the exact heading; its row stays as the
// scene set it. The vehicle drives, and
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
class Vehicle : public ControlledVehicle {
public:
    explicit Vehicle(std::string name) : ControlledVehicle(std::move(name)) {
        motion_mode = MotionMode::Floating;
    }

    real_t speed = 140;
    real_t turn_speed = 3;
    real_t turret_turn_speed = 0;
    int max_health = 1;
    int health = 1;

    // The team and player (id and name) controlling it.
    int team = 0;
    int owner_id = 0;
    std::string owner_name;

    void save_update(StateBuffer& out) const override {
        out.put(position);
        out.put(velocity);
        out.put(heading);
        out.put(turret_heading);
        out.put(health);
        out.put(visible);
        out.put(mount_.cooldown);
        const bool boosted = mount_.has_temporary_weapon() || mount_.has_fire_rate_boost();
        out.put(boosted);
        if (boosted) save_mount(mount_, out);
    }

    void apply_update(StateBuffer& in) override {
        Vec2 at, motion;
        in.get(at);
        in.get(motion);
        get_tree()->physics_space().correct_body(*this, at, motion);
        in.get(heading);
        in.get(turret_heading);
        in.get(health);
        in.get(visible);
        set_active(visible);
        predicted_dead_ = false;
        mount_.clear_boosts();
        mount_.clear_temporary_weapon();
        in.get(mount_.cooldown);
        bool boosted = false;
        in.get(boosted);
        if (boosted) load_mount(mount_, in);
    }

    void show_received_hit(uint64_t after, uint64_t through) override {
        auto* cosmetics = static_cast<CosmeticLayer*>(get_tree()->cosmetic_root);
        if (!cosmetics || !cosmetics->was_hit_shown(this, after, through)) play_hit();
    }

    virtual void take_damage(const Hit& hit) = 0;
    // Whether opponents should aim at it now (not while destroyed).
    virtual bool is_targetable() const { return !predicted_dead_; }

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
    const Node2D* nearest_opponent() const override;

    // The heading rounded to the nearest sheet column (or as is, without sprites).
    real_t shown(real_t h) const override {
        int columns = hull_ ? hull_->hframes : 0;
        if (columns < 1) return h;
        return static_cast<real_t>(column(h, columns)) * 2 * kPi / static_cast<real_t>(columns);
    }

    int get_health() const override { return health; }
    int get_max_health() const override { return max_health; }
    int get_team() const override { return team; }
    int get_owner_id() const override { return owner_id; }

    int heal(int amount) override {
        if (amount <= 0 || !is_targetable() || health <= 0 || health >= max_health) return 0;
        const int before = health;
        health = std::min(max_health, health + amount);
        return health - before;
    }

    const Weapon& get_weapon() const override { return mount_.get_active_weapon(); }
    const Weapon& get_base_weapon() const override { return mount_.weapon; }
    double get_weapon_cooldown() const override { return mount_.cooldown; }
    double get_shot_interval() const override { return mount_.get_shot_interval(); }
    bool has_fire_rate_boost() const override { return mount_.has_fire_rate_boost(); }
    double get_fire_rate_boost_remaining() const override { return mount_.fire_rate_remaining; }

    bool apply_fire_rate_boost(double interval_multiplier, double duration) override {
        return mount_.apply_fire_rate_boost(interval_multiplier, duration);
    }

    void clear_weapon_boosts() override { mount_.clear_boosts(); }
    bool has_temporary_weapon() const override { return mount_.has_temporary_weapon(); }
    double get_temporary_weapon_remaining() const override { return mount_.temporary_weapon_remaining; }

    bool equip_temporary_weapon(const Weapon& weapon, double duration) override {
        return mount_.equip_temporary_weapon(weapon, duration);
    }

    void clear_temporary_weapon() override { mount_.clear_temporary_weapon(); }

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
        if (key == "base_tint") return value.get(&base_tint_);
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
        if (key == "reload") {
            double interval = 0;
            if (!value.get(&interval) || !std::isfinite(interval) || !(interval > 0.0)) return false;
            mount_.weapon.shot_interval = interval;
            return true;
        }
        if (key == "shell_damage") return value.get(&mount_.weapon.shell_damage) && mount_.weapon.shell_damage > 0;
        return CharacterBody2D::_set(key, value);
    }

    // One tick: the body's own bookkeeping, then the controller's driving,
    // the turret and the gun.
    void _physics_process(double delta) override {
        const real_t dt = static_cast<real_t>(delta);
        if (!match_playing(get_tree())) return;
        if (predicted_dead_) return;  // dying in a prediction: held until agreed
        if (!tick_body(delta)) return;
        Controller* controls = prediction_controller ? prediction_controller : controller_;
        Drive d = controls ? controls->drive(*this, delta) : Drive{};
        steer(d.turn, d.drive, dt);
        mount_.tick(static_cast<double>(dt));
        if (turret_turn_speed <= 0) {
            turret_heading = heading;
        } else if (controls) {
            real_t diff = std::remainder(controls->aim_heading(*this) - turret_heading, 2 * kPi);
            real_t step = turret_turn_speed * dt;
            turret_heading = std::remainder(turret_heading + std::clamp(diff, -step, step), 2 * kPi);
        }
        last_input = {d.turn, d.drive, controls && controls->wants_fire(*this)};
        if (mount_.cooldown <= 0 && last_input.fire) {
            const Weapon& w = mount_.get_active_weapon();
            const real_t base_angle = shown(turret_heading);
            const int count = std::max(1, w.projectile_count);
            const real_t spread_rad = w.spread_degrees * kPi / 180.0f;
            SceneTree* tree = get_tree();
            auto* cosmetics = static_cast<CosmeticLayer*>(tree->cosmetic_root);
            const uint64_t tick = tree->get_physics_tick();
            // Agreed ticks create real shells; predicted ticks only show one.
            bool show = tree->allows(Feedback::Responsive);
            double ahead = 0;
            if (cosmetics && tree->tick_role == TickRole::Agreed && !cosmetics->was_shown(this, tick)) {
                // Agreed but never shown (a guessed input said no shot):
                // show it where it is by now.
                show = true;
                ahead = static_cast<double>(tree->present_tick - tick) * tree->get_physics_delta();
                ++cosmetics->late_shots;
            } else if (cosmetics && tree->tick_role == TickRole::Present) {
                cosmetics->record_shot(this, tick);
                ++cosmetics->presented_shots;
            }
            Node* world = world_of(this);
            const uint32_t targets = opponent_layers(team);
            for (int i = 0; i < count; ++i) {
                real_t angle = base_angle;
                if (count > 1) {
                    real_t t = static_cast<real_t>(i) / static_cast<real_t>(count - 1) - 0.5f;
                    angle = base_angle + t * spread_rad;
                }
                Vec2 dir = direction(angle);
                const Vec2 at = position + dir * w.muzzle;
                if (!tree->is_predicting()) {
                    Hit hit{w.shell_damage, owner_id, team, "shell", w.id};
                    world->add_child<Bullet>(at, dir * w.shell_speed, w.shell_life, std::move(hit), targets,
                                             w.bright_shells);
                    if (auto* events = find_events(tree)) {
                        events->fired.emit({owner_id, tick, at, dir * w.shell_speed, w.shell_life, team, w.bright_shells});
                    }
                }
                if (cosmetics && show) {
                    cosmetics->add_shot(at, dir * w.shell_speed, w.shell_life, team, w.bright_shells, ahead);
                }
            }
            mount_.cooldown = mount_.get_shot_interval();
            if (show && !shot_sfx_.empty()) tree->audio().play(shot_sfx_, shot_sfx_gain_);
        }
        if (Trace* trace = get_tree()->sim_trace) {
            trace->value(position.x);
            trace->value(position.y);
            trace->value(static_cast<int32_t>(health));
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
        Color tint = flash_ > 0 ? Color{255, 120, 120} : base_tint_;
        tint.a = tint_alpha();
        set_sprite_tint(tint);
    }

    void _draw(Canvas& canvas) override {
        if (hull_) return;  // the sprites draw it
        Transform2D turned = canvas.get_transform() * Transform2D::from({}, get_drawn_pose().heading, {1, 1});
        canvas.set_transform(turned);
        canvas.fill_rect({-16, -14}, {32, 6}, Color{40, 50, 40, 255});  // tracks
        canvas.fill_rect({-16, 8}, {32, 6}, Color{40, 50, 40, 255});
        canvas.fill_rect({-14, -8}, {28, 16}, Color{90, 150, 90, 255});  // hull
        canvas.fill_rect({0, -2}, {22, 4}, Color{50, 70, 50, 255});      // barrel
        canvas.fill_circle({0, 0}, 7, Color{120, 190, 120, 255});        // turret
    }

    void _save_state(StateBuffer& out) const override {
        ControlledVehicle::_save_state(out);
        out.put(heading);
        out.put(turret_heading);
        out.put(health);
        out.put(predicted_dead_);
        save_mount(mount_, out);
    }

    void _load_state(StateBuffer& in) override {
        ControlledVehicle::_load_state(in);
        in.get(heading);
        in.get(turret_heading);
        in.get(health);
        in.get(predicted_dead_);
        load_mount(mount_, in);
    }

    // Feedback for a hit that isn't fatal, shown once: at the present tick,
    // or when agreed if no present tick saw it (a shell that lands inside
    // the delay window).
    void show_hit() {
        SceneTree* tree = get_tree();
        auto* cosmetics = static_cast<CosmeticLayer*>(tree->cosmetic_root);
        const uint64_t tick = tree->get_physics_tick();
        const bool missed = cosmetics && tree->tick_role == TickRole::Agreed &&
                            !cosmetics->was_hit_shown(this, tick, tick);
        if (!tree->allows(Feedback::Responsive) && !missed) return;
        if (cosmetics) cosmetics->record_hit(this, tick);
        play_hit();
    }

    // Sets the alpha the sprites are drawn with (for blinking).
    virtual uint8_t tint_alpha() const { return 255; }

    void start_flash() { flash_ = kFlashSeconds; }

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
    // Where explosions go: the cosmetic layer when a session predicts.
    void add_explosion(real_t size) {
        if (auto* cosmetics = static_cast<CosmeticLayer*>(get_tree()->cosmetic_root)) {
            cosmetics->add_burst(position, size);
        } else {
            world_of(this)->add_child<Explosion>(position, size);
        }
    }

    void report_destroyed(const Hit& hit, int points) {
        Events* events = find_events(get_tree());
        if (!events) return;
        UnitDestroyed e;
        e.victim = owner_name.empty() ? get_name() : owner_name;
        e.victim_id = owner_id;
        e.victim_team = team;
        e.points = points;
        e.attacker_id = hit.attacker_id;
        e.attacker_team = hit.attacker_team;
        e.cause = hit.cause;
        e.weapon_id = hit.weapon_id;
        e.position = position;
        events->unit_destroyed.emit(e);
    }

    // The vehicle's mounted weapon (set by each vehicle type; reload and
    // shell_damage are also scene properties). Shells hit opponents.
    WeaponMount mount_;
    // Destroyed in a predicted tick: it stops acting but stays until the
    // destruction is agreed.
    bool predicted_dead_ = false;
    std::string shot_sfx_;
    real_t shot_sfx_gain_ = 1.0f;
    std::string hit_sfx_;
    real_t hit_sfx_gain_ = 1.0f;

private:
    void play_hit() {
        start_flash();
        if (!hit_sfx_.empty()) get_tree()->audio().play(hit_sfx_, hit_sfx_gain_);
    }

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
        const VisualPose drawn = get_drawn_pose();
        if (hull_) show_heading(*hull_, drawn.heading);
        if (turret_) show_heading(*turret_, drawn.turret_heading);
    }

    // Shows the sheet column nearest `h`, rotated by the remainder (at
    // most half a column) so the sprite turns smoothly.
    static void show_heading(Sprite2D& sprite, real_t h) {
        int col = column(h, sprite.hframes);
        sprite.set_frame_coords(col, sprite.get_frame_row());
        real_t column_angle = static_cast<real_t>(col) * 2 * kPi / static_cast<real_t>(sprite.hframes);
        sprite.rotation = std::remainder(h - column_angle, 2 * kPi);
    }

    void set_sprite_tint(Color tint) {
        for (Sprite2D* sprite : {hull_, turret_}) {
            if (sprite) sprite->modulate = tint;
        }
    }

    Controller* controller_ = nullptr;
    Sprite2D* hull_ = nullptr;
    Sprite2D* turret_ = nullptr;
    Color base_tint_{255, 255, 255};
    double flash_ = 0;
};

const Node2D* Vehicle::nearest_opponent() const {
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
        if (is_queued_for_deletion() || spent_) return;
        if (body->is_in_group("vehicles")) static_cast<Vehicle*>(body)->take_damage(hit_);
        // With cosmetic shells, the shell that was shown makes the spark.
        if (!get_tree()->cosmetic_root) get_parent()->add_child<Explosion>(position, 8.0f);
        retire();
    });
}

// A shell shown on the local clock. It flies on its own and stops at the
// first wall or opponent it meets in the world as shown, but never
// touches the simulation: the real shell decides what was hit.
class CosmeticShot : public Node2D {
public:
    CosmeticShot(Vec2 at, Vec2 velocity, double life, int team, bool bright)
        : Node2D("CosmeticShot"), velocity_(velocity), life_(life), team_(team), bright_(bright) {
        position = at;
    }

protected:
    void _process(double delta) override {
        position += velocity_ * static_cast<real_t>(delta);
        life_ -= delta;
        if (life_ <= 0) {
            queue_free();
        } else if (meets_something()) {
            static_cast<CosmeticLayer*>(get_parent())->add_burst(position, 8.0f);
            queue_free();
        }
    }

    void _draw(Canvas& canvas) override { draw_shell(canvas, velocity_, bright_); }

private:
    bool meets_something() const {
        const Shape2D shell = Shape2D::circle(3);
        for (CollisionObject2D* object : get_tree()->physics_space().get_objects()) {
            bool stops = false;
            if (object->kind() == CollisionObject2D::Kind::Static) {
                stops = (object->collision_layer & kLayerWorld) != 0;
            } else if (object->is_in_group("vehicles")) {
                const auto* vehicle = static_cast<const Vehicle*>(object);
                stops = vehicle->team != team_ && vehicle->is_targetable() && vehicle->visible;
            }
            if (!stops) continue;
            for (const CollisionShape2D* s : object->get_shapes()) {
                Contact contact;
                if (!s->disabled && collide_shapes(shell, position, s->shape, s->get_global_position(), &contact)) {
                    return true;
                }
            }
        }
        return false;
    }

    Vec2 velocity_;
    double life_;
    int team_;
    bool bright_;
};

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
        mount_.weapon.id = "tank_cannon";
        mount_.weapon.muzzle = 30;
        mount_.weapon.shell_speed = 520;
        mount_.weapon.shell_life = 0.6;
        mount_.weapon.shell_damage = 1;
        mount_.weapon.bright_shells = true;
        mount_.weapon.shot_interval = 0.34;
        shot_sfx_ = "res://assets/sfx/player-shot.wav";
        shot_sfx_gain_ = 0.30f;
        hit_sfx_ = "res://assets/sfx/shield-hit.wav";
        hit_sfx_gain_ = 0.45f;
    }

    void save_update(StateBuffer& out) const override {
        Vehicle::save_update(out);
        out.put(safe_time_);
    }
    void apply_update(StateBuffer& in) override {
        Vehicle::apply_update(in);
        const double before = safe_time_;
        in.get(safe_time_);
        // Only a respawn makes a tank safe for this much longer.
        respawned = safe_time_ > before + kHitSafe;
        if (respawned) smoother.snap();
        report_health();
    }

    static constexpr double kRespawnSafe = 1.5;
    static constexpr double kHitSafe = 0.4;

    void take_damage(const Hit& hit) override {
        if (safe_time_ > 0 || predicted_dead_) return;
        health -= hit.amount;
        safe_time_ = kHitSafe;
        if (health <= 0 && get_tree()->is_predicting()) {
            predicted_dead_ = true;  // losing a life waits for agreement
        } else if (health <= 0) {
            if (get_tree()->allows(Feedback::Responsive)) start_flash();
            get_tree()->audio().play("res://assets/sfx/big-boom.wav", 0.85f);
            report_destroyed(hit, 0);
            if (Lives* lives = find_lives(get_tree())) lives->lose_life();
            add_explosion(24.0f);
            position = start_position_;
            heading = start_heading_;
            turret_heading = heading;
            smoother.snap();
            respawned = true;
            velocity = {};
            health = max_health;
            safe_time_ = kRespawnSafe;
            clear_weapon_boosts();
            clear_temporary_weapon();
        } else {
            show_hit();
        }
        report_health();
    }

    int heal(int amount) override {
        const int restored = Vehicle::heal(amount);
        if (restored > 0) report_health();
        return restored;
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

    void _save_state(StateBuffer& out) const override {
        Vehicle::_save_state(out);
        out.put(safe_time_);
    }

    void _load_state(StateBuffer& in) override {
        Vehicle::_load_state(in);
        in.get(safe_time_);
        if (prediction_controller) report_health();
    }

    uint8_t tint_alpha() const override {
        bool blink = safe_time_ > kHitSafe && static_cast<int>(safe_time_ * 10) % 2 == 1;
        return blink ? 70 : 255;
    }

private:
    void report_health() {
        Node* own = get_parent()->get_node("Health");
        PlayerHealth* readout = own && own->is_in_group("player_health")
                                  ? static_cast<PlayerHealth*>(own) : find_player_health(get_tree());
        if (readout) {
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
// Area2D named "Hitbox" damages opponents on contact.
// Destroyed, it scores and explodes; then it's removed,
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
        mount_.weapon.id = "enemy_cannon";
        mount_.weapon.muzzle = 26;
        mount_.weapon.shell_speed = 260;
        mount_.weapon.shell_life = 1.2;
        mount_.weapon.shell_damage = 20;
        mount_.weapon.bright_shells = false;
        mount_.weapon.shot_interval = 2.0;
        shot_sfx_ = "res://assets/sfx/enemy-shot.wav";
        shot_sfx_gain_ = 0.40f;
        hit_sfx_ = "res://assets/sfx/armour-hit.wav";
        hit_sfx_gain_ = 0.25f;
    }

    void take_damage(const Hit& hit) override {
        if (dead_ || predicted_dead_) return;
        health -= hit.amount;
        if (health > 0) {
            show_hit();
            return;
        }
        if (get_tree()->is_predicting()) {
            predicted_dead_ = true;  // stays drawn until the death is agreed
            return;
        }
        if (get_tree()->allows(Feedback::Responsive)) start_flash();
        dead_ = true;
        get_tree()->audio().play(
            max_health >= 4 ? "res://assets/sfx/big-boom.wav" : "res://assets/sfx/boom.wav",
            max_health >= 4 ? 0.85f : 0.70f);
        clear_weapon_boosts();
        clear_temporary_weapon();
        report_destroyed(hit, score_);
        add_explosion(24.0f);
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
        start_position_ = position;
        start_heading_ = heading;
        Node* hitbox = get_node("Hitbox");
        CollisionObject2D* object = hitbox ? hitbox->as_collision_object() : nullptr;
        if (object && object->kind() == CollisionObject2D::Kind::Area) {
            // The hitbox looks only for opponents (see set_team).
            static_cast<Area2D*>(object)->body_entered.connect([this](Node2D* body) {
                if (!body->is_in_group("vehicles")) return;
                auto* other = static_cast<Vehicle*>(body);
                if (other->team != team) other->take_damage(Hit{contact_damage_, owner_id, team, "ram", {}});
            });
        }
    }

    bool _set(std::string_view key, const Value& value) override {
        if (key == "score") return value.get(&score_);
        if (key == "contact_damage") return value.get(&contact_damage_);
        if (key == "respawn_seconds") return value.get(&respawn_seconds_);
        return Vehicle::_set(key, value);
    }

    bool is_targetable() const override { return !dead_ && Vehicle::is_targetable(); }

    void _save_state(StateBuffer& out) const override {
        Vehicle::_save_state(out);
        out.put(dead_);
        out.put(respawn_time_);
    }

    void _load_state(StateBuffer& in) override {
        Vehicle::_load_state(in);
        in.get(dead_);
        in.get(respawn_time_);
    }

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
        smoother.snap();
        respawned = true;
        health = max_health;
        clear_weapon_boosts();
        clear_temporary_weapon();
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
class HumanController : public CommandController {
public:
    Drive drive(const ControlledVehicle& vehicle, double dt) override {
        set_input(read_player_input(*get_tree(), vehicle));
        return CommandController::drive(vehicle, dt);
    }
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
        // Removal is a tree change, so it waits for an agreed tick.
        if (get_tree()->is_predicting()) return;
        if (!body_name_.empty() && !get_node(body_name_) && !is_queued_for_deletion()) queue_free();
    }

    void _save_state(StateBuffer& out) const override { out.put(score); }
    void _load_state(StateBuffer& in) override { in.get(score); }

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

}  // namespace

PlayerInput read_player_input(const SceneTree& tree, const ControlledVehicle& vehicle) {
    const Input& input = tree.input();
    const PointerState& p = input.pointer();
    PlayerInput d;
    d.turn = input.get_axis("move_left", "move_right");
    d.drive = input.get_axis("move_down", "move_up");
    d.fire = input.is_action_pressed("fire");
    if (p.down) {
        // Steer towards the pointer, drive while it's ahead, and fire.
        d.fire = true;
        Vec2 to = tree.screen_to_world(p.position) - vehicle.position;
        if (to.length() > 12) {
            real_t want = std::atan2(to.y, to.x);
            real_t diff = std::remainder(want - vehicle.heading, 2 * kPi);
            d.turn = std::clamp(diff * 4, -1.0f, 1.0f);
            d.drive = std::cos(diff) > 0.7f ? 1.0f : 0.0f;
        }
    }
    return d;
}

namespace {
void save_weapon(const Weapon& w, StateBuffer& out) {
    out.put_string(w.id);
    out.put(w.muzzle);
    out.put(w.shell_speed);
    out.put(w.shell_life);
    out.put(w.shell_damage);
    out.put(w.bright_shells);
    out.put(w.shot_interval);
    out.put(w.projectile_count);
    out.put(w.spread_degrees);
}

void load_weapon(Weapon& w, StateBuffer& in) {
    in.get_string(w.id);
    in.get(w.muzzle);
    in.get(w.shell_speed);
    in.get(w.shell_life);
    in.get(w.shell_damage);
    in.get(w.bright_shells);
    in.get(w.shot_interval);
    in.get(w.projectile_count);
    in.get(w.spread_degrees);
}
}  // namespace

void save_mount(const WeaponMount& m, StateBuffer& out) {
    save_weapon(m.temporary_weapon, out);
    out.put(m.temporary_weapon_active);
    out.put(m.temporary_weapon_remaining);
    out.put(m.cooldown);
    out.put(m.fire_rate_interval_multiplier);
    out.put(m.fire_rate_remaining);
}

void load_mount(WeaponMount& m, StateBuffer& in) {
    load_weapon(m.temporary_weapon, in);
    in.get(m.temporary_weapon_active);
    in.get(m.temporary_weapon_remaining);
    in.get(m.cooldown);
    in.get(m.fire_rate_interval_multiplier);
    in.get(m.fire_rate_remaining);
}

double WeaponMount::get_shot_interval() const {
    return get_active_weapon().shot_interval *
           (has_fire_rate_boost() ? fire_rate_interval_multiplier : 1.0);
}

bool WeaponMount::apply_fire_rate_boost(double interval_multiplier, double duration) {
    if (!std::isfinite(interval_multiplier) || !(interval_multiplier > 0.0 && interval_multiplier < 1.0)) {
        return false;
    }
    if (!std::isfinite(duration) || !(duration > 0.0)) return false;
    fire_rate_interval_multiplier = interval_multiplier;
    fire_rate_remaining = duration;
    return true;
}

void WeaponMount::clear_boosts() {
    fire_rate_interval_multiplier = 1.0;
    fire_rate_remaining = 0;
}

bool WeaponMount::equip_temporary_weapon(const Weapon& next, double duration) {
    if (next.id.empty()) return false;
    if (!std::isfinite(next.shot_interval) || !(next.shot_interval > 0.0)) return false;
    if (!std::isfinite(next.shell_speed) || !(next.shell_speed > 0.0)) return false;
    if (!std::isfinite(next.shell_life) || !(next.shell_life > 0.0)) return false;
    if (next.shell_damage <= 0 || next.projectile_count < 1) return false;
    if (!std::isfinite(next.spread_degrees) || next.spread_degrees < 0.0f || next.spread_degrees >= 360.0f) {
        return false;
    }
    if (!std::isfinite(duration) || !(duration > 0.0)) return false;
    temporary_weapon = next;
    temporary_weapon_active = true;
    temporary_weapon_remaining = duration;
    return true;
}

void WeaponMount::clear_temporary_weapon() {
    temporary_weapon_active = false;
    temporary_weapon_remaining = 0;
}

void WeaponMount::tick(double delta) {
    cooldown = std::max(0.0, cooldown - delta);
    if (fire_rate_remaining > 0) {
        fire_rate_remaining = std::max(0.0, fire_rate_remaining - delta);
        if (fire_rate_remaining <= 0) fire_rate_interval_multiplier = 1.0;
    }
    if (temporary_weapon_active) {
        temporary_weapon_remaining = std::max(0.0, temporary_weapon_remaining - delta);
        if (temporary_weapon_remaining <= 0) temporary_weapon_active = false;
    }
}

void ControlledVehicle::save_state(StateBuffer& out) const {
    save_prediction(out);
    if (prediction_controller) prediction_controller->save_prediction(out);
}

void ControlledVehicle::load_state(StateBuffer& in) {
    restore_prediction(in);
    if (prediction_controller) prediction_controller->restore_prediction(in);
}

void BotVehicleController::possessed(const ControlledVehicle& vehicle) {
    (void)vehicle;
    clear_move_order();
    penalties_.clear();
}

void BotVehicleController::respawned(const ControlledVehicle& vehicle) {
    (void)vehicle;
    clear_move_order();
    penalties_.clear();
}

void BotVehicleController::clear_move_order() {
    follower_.clear();
    goal_node_ = kInvalidNavNode;
    reconsider_time_ = 0;
    head_on_cooldown_ = 0;
    has_reconsider_timer_ = false;
    may_stop_ = true;
    may_wait_ = true;
    aiming_ = false;
}

void BotVehicleController::add_edge_penalty(NavNodeId from, NavNodeId to, real_t extra_cost,
                                            double duration) {
    if (from == kInvalidNavNode || to == kInvalidNavNode || duration <= 0.0 || extra_cost <= 0.0f) return;
    for (TimedEdgePenalty& entry : penalties_) {
        if (entry.penalty.from == from && entry.penalty.to == to) {
            entry.penalty.extra_cost = std::max(entry.penalty.extra_cost, extra_cost);
            entry.remaining = std::max(entry.remaining, duration);
            return;
        }
    }
    penalties_.push_back(TimedEdgePenalty{{from, to, extra_cost}, duration});
}

bool BotVehicleController::set_move_destination(const ControlledVehicle& vehicle, Vec2 destination,
                                                NavNodeId start_override) {
    const NavGraph* graph = find_nav_graph(get_tree());
    if (!graph) {
        goal_node_ = kInvalidNavNode;
        follower_.set_direct_target(destination);
        return true;
    }

    const NavNodeId start =
        start_override != kInvalidNavNode ? start_override : graph->find_nearest_node(vehicle.position);
    const NavNodeId goal = graph->find_nearest_node(destination);
    if (start == kInvalidNavNode || goal == kInvalidNavNode) {
        goal_node_ = kInvalidNavNode;
        follower_.set_path({}, vehicle.position);
        return false;
    }

    std::vector<NavEdgePenalty> active;
    active.reserve(penalties_.size());
    for (const TimedEdgePenalty& entry : penalties_) {
        if (entry.remaining > 0.0) active.push_back(entry.penalty);
    }

    const NavPath path = find_path(*graph, start, goal, active);
    goal_node_ = goal;
    follower_.set_path(path, vehicle.position);
    return path.reachable;
}

BotVehicleController::TeammateAhead BotVehicleController::check_teammate_ahead(
    const ControlledVehicle& vehicle) const {
    const SceneTree* tree = get_tree();
    if (!tree) return TeammateAhead::None;
    const Vec2 fwd = direction(vehicle.heading);
    TeammateAhead result = TeammateAhead::None;
    for (Node* n : tree->get_nodes_in_group("vehicles")) {
        const auto* other = static_cast<const Vehicle*>(n);
        if (other == &vehicle || other->team != vehicle.get_team() || !other->visible || !other->is_targetable()) {
            continue;
        }
        const Vec2 rel = other->position - vehicle.position;
        const real_t along = rel.dot(fwd);
        const real_t lateral = std::fabs(rel.x * (-fwd.y) + rel.y * fwd.x);
        if (along > 4.0f && along < 44.0f && lateral < 26.0f) {
            const Vec2 other_fwd = direction(other->heading);
            if (other_fwd.dot(fwd) < -0.5f) {
                // In head-on encounters, higher-ID bot backs out and replans; lower-ID holds briefly.
                if (vehicle.get_owner_id() > other->get_owner_id()) return TeammateAhead::HeadOnReplan;
                result = TeammateAhead::Yield;
            } else if (along < 38.0f && result == TeammateAhead::None) {
                result = TeammateAhead::Yield;
            }
        }
    }
    return result;
}

void BotVehicleController::follow_received_order(const ControlledVehicle& vehicle, bool valid, Vec2 goal) {
    clear_move_order();
    penalties_.clear();
    has_received_order_ = true;
    received_order_ = {goal, valid, 0};
    if (valid) set_move_destination(vehicle, goal);
}

Drive BotVehicleController::drive(const ControlledVehicle& vehicle, double delta) {
    for (TimedEdgePenalty& entry : penalties_) entry.remaining -= delta;
    penalties_.erase(std::remove_if(penalties_.begin(), penalties_.end(),
                                    [](const TimedEdgePenalty& entry) { return entry.remaining <= 0.0; }),
                     penalties_.end());

    if (has_reconsider_timer_) reconsider_time_ -= delta;
    head_on_cooldown_ = std::max(0.0, head_on_cooldown_ - delta);

    Vec2 aim;
    if (fixed_gun_ && may_stop_ && find_target(vehicle, &aim)) {
        aiming_ = true;
        const Vec2 to = aim - vehicle.position;
        const real_t diff = std::remainder(std::atan2(to.y, to.x) - vehicle.heading, 2 * kPi);
        Drive command{std::clamp(diff * 4, -1.0f, 1.0f), 0};
        if (std::fabs(diff) < 0.4f && to.length() > kCloseInRange) command.drive = 1;
        if (std::fabs(diff) < 0.4f && to.length() < kBackOffRange) command.drive = -1;
        return command;
    }
    real_t ambush = 0;
    if (fixed_gun_ && may_stop_ && may_wait_ && find_ambush(vehicle, &ambush)) {
        aiming_ = true;
        const real_t diff = std::remainder(ambush - vehicle.heading, 2 * kPi);
        return {std::clamp(diff * 4, -1.0f, 1.0f), 0};
    }
    if (aiming_) clear_move_order();  // it isn't where it left its way

    const TeammateAhead ahead = check_teammate_ahead(vehicle);
    if (ahead == TeammateAhead::HeadOnReplan && head_on_cooldown_ <= 0.0 &&
        follower_.get_status() == MoveStatus::Moving &&
        follower_.get_blocked_from_node() != kInvalidNavNode) {
        follower_.mark_blocked();
        head_on_cooldown_ = 1.0;
    }

    const MoveStatus status = follower_.get_status();
    if (has_received_order_ && (!received_order_.valid || status == MoveStatus::Arrived ||
                                status == MoveStatus::Unreachable)) return {};
    const bool timer_expired = has_reconsider_timer_ && reconsider_time_ <= 0.0;
    if (status == MoveStatus::Idle || status == MoveStatus::Arrived || status == MoveStatus::Blocked ||
        status == MoveStatus::Unreachable || timer_expired) {
        NavNodeId start_override = kInvalidNavNode;
        if (status == MoveStatus::Blocked) {
            start_override = follower_.get_blocked_from_node();
            add_edge_penalty(start_override, follower_.get_blocked_to_node(), 600.0f, 3.0);
        }

        const MoveOrder order = has_received_order_ ? received_order_ : choose_move_order(vehicle, status);
        if (!order.valid) {
            clear_move_order();
        } else {
            const NavGraph* graph = find_nav_graph(get_tree());
            const bool keep_graph_path =
                graph && status == MoveStatus::Moving && goal_node_ != kInvalidNavNode &&
                graph->find_nearest_node(order.destination) == goal_node_;
            const bool keep_direct_path =
                !graph && status == MoveStatus::Moving && !follower_.get_path().waypoints.empty() &&
                (follower_.get_path().waypoints.back() - order.destination).length() < 4.0f;

            if (!keep_graph_path && !keep_direct_path) {
                set_move_destination(vehicle, order.destination, start_override);
                if (order.exact) follower_.extend_path(order.destination);
            }
            may_stop_ = order.may_stop;
            may_wait_ = order.may_wait;
            has_reconsider_timer_ = order.reconsider_after > 0.0;
            reconsider_time_ = order.reconsider_after;
        }
    }

    const bool yield_throttle = (ahead != TeammateAhead::None);
    const SteeringCommand cmd = follower_.step(vehicle.position, vehicle.heading, delta, yield_throttle);
    return {cmd.turn, cmd.drive};
}

real_t BotVehicleController::aim_heading(const ControlledVehicle& vehicle) {
    const Node2D* target = has_received_order_ ? received_target_ : vehicle.nearest_opponent();
    if (!target) return vehicle.turret_heading;
    const Vec2 to = target->position - vehicle.position;
    return std::atan2(to.y, to.x);
}

bool BotVehicleController::find_shot(const ControlledVehicle& vehicle, Vec2 from, const ControlledVehicle& opponent,
                                     Vec2* aim) const {
    const real_t distance = (opponent.position - from).length();
    *aim = opponent.position + opponent.velocity * (distance / std::max(vehicle.get_weapon().shell_speed, 1.0f));
    if (distance > fire_range_ ||
        !get_tree()->physics_space().is_path_clear(from, opponent.position, kShellRadius, kLayerWorld)) {
        return false;
    }
    // Shells fly along the nearest heading the vehicle is drawn in, so from
    // some places none of them hits.
    const Vec2 to = *aim - from;
    const real_t want = std::atan2(to.y, to.x);
    return std::fabs(std::remainder(want - vehicle.shown(want), 2 * kPi)) * to.length() < kHitWidth;
}

bool BotVehicleController::find_target(const ControlledVehicle& vehicle, Vec2* aim) const {
    real_t best = 0;
    bool found = false;
    for (Node* node : get_tree()->get_nodes_in_group("vehicles")) {
        const auto* other = static_cast<const Vehicle*>(node);
        const real_t distance = (other->position - vehicle.position).length();
        Vec2 at;
        if (other->team == vehicle.get_team() || !other->is_targetable() || (found && distance >= best) ||
            !find_shot(vehicle, vehicle.position, *other, &at)) {
            continue;
        }
        best = distance;
        *aim = at;
        found = true;
    }
    return found;
}

int BotVehicleController::count_lines_to(const ControlledVehicle& vehicle, Vec2 at) const {
    int lines = 0;
    for (Node* node : get_tree()->get_nodes_in_group("vehicles")) {
        const auto* other = static_cast<const Vehicle*>(node);
        if (other->team == vehicle.get_team() || !other->is_targetable()) continue;
        if (get_tree()->physics_space().is_path_clear(other->position, at, kShellRadius, kLayerWorld)) ++lines;
    }
    return lines;
}

bool BotVehicleController::find_ambush(const ControlledVehicle& vehicle, real_t* heading) const {
    if (count_lines_to(vehicle, vehicle.position) > 0) return false;
    const Weapon& weapon = vehicle.get_weapon();
    const real_t turn_speed = std::max(static_cast<const Vehicle&>(vehicle).turn_speed, 0.1f);
    const PhysicsSpace2D& space = get_tree()->physics_space();
    real_t best = 0;
    bool found = false;
    for (Node* node : get_tree()->get_nodes_in_group("vehicles")) {
        const auto* other = static_cast<const Vehicle*>(node);
        if (other->team == vehicle.get_team() || !other->is_targetable()) continue;
        for (real_t time = 0; time <= kAmbushSeconds; time += 0.05f) {
            const Vec2 to = other->position + other->velocity * time - vehicle.position;
            const real_t distance = to.length();
            const real_t want = std::atan2(to.y, to.x);
            const real_t shown = vehicle.shown(want);
            if (distance > fire_range_ || std::fabs(std::remainder(want - shown, 2 * kPi)) * distance > kHitWidth) continue;
            const bool turn = std::fabs(std::remainder(shown - vehicle.shown(vehicle.heading), 2 * kPi)) > 0.01f;
            const real_t turning = turn ? std::fabs(std::remainder(shown - vehicle.heading, 2 * kPi)) / turn_speed : 0;
            if (turning + distance / std::max(weapon.shell_speed, 1.0f) > time) continue;
            // Rather wait a little than turn away from where one will come.
            const real_t cost = time + (turn ? kStayPut : 0);
            if (found && cost >= best) break;
            if (!space.is_path_clear(vehicle.position, vehicle.position + to, kShellRadius, kLayerWorld)) continue;
            best = cost;
            found = true;
            *heading = turn ? shown : vehicle.heading;
            break;
        }
    }
    return found;
}

bool BotVehicleController::wants_fire(const ControlledVehicle& vehicle) {
    if (fixed_gun_) {
        for (Node* node : get_tree()->get_nodes_in_group("vehicles")) {
            const auto* other = static_cast<const Vehicle*>(node);
            Vec2 aim;
            if (other->team == vehicle.get_team() || !other->is_targetable() ||
                !find_shot(vehicle, vehicle.position, *other, &aim)) {
                continue;
            }
            const Vec2 to = aim - vehicle.position;
            const real_t off = std::remainder(std::atan2(to.y, to.x) - vehicle.shown(vehicle.heading), 2 * kPi);
            if (std::fabs(off) * to.length() < kHitWidth) return true;
        }
        return false;
    }
    const Node2D* target = has_received_order_ ? received_target_ : vehicle.nearest_opponent();
    if (!target) return false;
    const Vec2 to = target->position - vehicle.position;
    const real_t aim = std::atan2(to.y, to.x);
    const real_t diff = std::remainder(aim - vehicle.shown(vehicle.turret_heading), 2 * kPi);
    return std::fabs(diff) < 0.2f && to.length() < fire_range_;
}

void BotVehicleController::_save_state(StateBuffer& out) const {
    follower_.save_state(out);
    out.put(goal_node_);
    out.put(reconsider_time_);
    out.put(head_on_cooldown_);
    out.put(has_reconsider_timer_);
    out.put_vector(penalties_);
    out.put(may_stop_);
    out.put(may_wait_);
    out.put(aiming_);
}

void BotVehicleController::_load_state(StateBuffer& in) {
    follower_.load_state(in);
    in.get(goal_node_);
    in.get(reconsider_time_);
    in.get(head_on_cooldown_);
    in.get(has_reconsider_timer_);
    in.get_vector(penalties_);
    in.get(may_stop_);
    in.get(may_wait_);
    in.get(aiming_);
}

CosmeticLayer::CosmeticLayer() {
    set_name("Cosmetics");
    layer = 0;  // over the world, under the HUD
}

void CosmeticLayer::_ready() {
    if (!get_tree()->cosmetic_root) get_tree()->cosmetic_root = this;
}

void CosmeticLayer::_exit_tree() {
    if (get_tree()->cosmetic_root == this) get_tree()->cosmetic_root = nullptr;
}

void CosmeticLayer::_process(double delta) {
    (void)delta;
    offset = get_tree()->get_canvas_transform().origin;
}

void CosmeticLayer::add_shot(Vec2 at, Vec2 velocity, double life, int team, bool bright, double ahead) {
    if (ahead >= life) return;
    add_child<CosmeticShot>(at + velocity * static_cast<real_t>(ahead), velocity, life - ahead, team, bright);
}

void CosmeticLayer::add_burst(Vec2 at, real_t size) { add_child<Explosion>(at, size); }

bool CosmeticLayer::was_shown(const void* shooter, uint64_t tick) const {
    return std::any_of(shown_.begin(), shown_.end(),
                       [&](const Shown& s) { return s.vehicle == shooter && s.tick == tick; });
}

bool CosmeticLayer::was_hit_shown(const void* target, uint64_t first, uint64_t last) const {
    return std::any_of(shown_hits_.begin(), shown_hits_.end(), [&](const Shown& s) {
        return s.vehicle == target && s.tick + kHitTickSlack >= first && s.tick <= last + kHitTickSlack;
    });
}

void CosmeticLayer::forget_before(uint64_t tick) {
    std::erase_if(shown_, [tick](const Shown& s) { return s.tick < tick; });
    std::erase_if(shown_hits_, [tick](const Shown& s) { return s.tick + kHitTickSlack < tick; });
}

bool BotVehicleController::_set(std::string_view key, const Value& value) {
    if (key == "fire_range") return value.get(&fire_range_);
    if (key == "fixed_gun") return value.get(&fixed_gun_);
    return Controller::_set(key, value);
}

int combat_player_id(const Node& node) {
    return node.is_in_group("participants") ? static_cast<const Player&>(node).id() : 0;
}

ControlledVehicle* as_controlled_vehicle(Node* node) {
    return (node && node->is_in_group("vehicles")) ? static_cast<Vehicle*>(node) : nullptr;
}

const ControlledVehicle* as_controlled_vehicle(const Node* node) {
    return (node && node->is_in_group("vehicles")) ? static_cast<const Vehicle*>(node) : nullptr;
}

void register_vehicle_combat_types(NodeRegistry& registry) {
    registry.add<Tank>("Tank");
    registry.add<Enemy>("Enemy");
    registry.add<Player>("Player");
    registry.add<HumanController>("HumanController");
}

}  // namespace pocket

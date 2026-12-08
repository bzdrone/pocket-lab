#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "engine/physics/area_2d.h"
#include "engine/physics/collision_shape_2d.h"
#include "engine/scene_file.h"
#include "engine/scene_tree.h"
#include "engine/sprite_2d.h"
#include "engine/value.h"
#include "features/vehicle_combat.h"
#include "game/common.h"
#include "game/scenes.h"

namespace pocket {

namespace {

constexpr real_t kPi = 3.14159265f;

// A bot that drives the roads. Every so often (or when its vehicle runs
// into something) it picks a new direction, north, south, east or west:
// when the nearest opponent is within chase_range, half the time the one
// most towards it; otherwise at random. The kit executes the heading
// and engages nearby opponents.
//
// Properties: seed (repeatable choices; derived from the vehicle's start
// position if not given), chase_range, fire_range.
class BotController : public BotVehicleController {
public:
    BotController() : BotVehicleController("BotController") {}

    void possessed(const ControlledVehicle& vehicle) override {
        BotVehicleController::possessed(vehicle);
        if (!seeded_) {
            // No seed given: derive one from where it starts, so units from
            // the same scene file still choose differently.
            rng_ = static_cast<uint32_t>(vehicle.position.x * 73.0f) * 2654435761u ^
                   static_cast<uint32_t>(vehicle.position.y * 31.0f) * 40503u;
        }
    }

protected:
    bool _set(std::string_view key, const Value& value) override {
        if (key == "seed") return seeded_ = value.get(&rng_);
        if (key == "chase_range") return value.get(&chase_range_);
        return BotVehicleController::_set(key, value);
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

    HeadingOrder choose_heading(const ControlledVehicle& vehicle, real_t previous_heading) override {
        const double delay = 1.0 + static_cast<double>(next_random() % 1500) / 1000.0;
        real_t heading = previous_heading;
        real_t current = std::round(vehicle.heading / (kPi / 2)) * (kPi / 2);
        real_t options[4] = {0, kPi / 2, kPi, -kPi / 2};
        // Never straight back, unless it has just hit something.
        auto allowed = [&](real_t h) {
            return vehicle.is_on_wall() || std::fabs(std::remainder(h - current - kPi, 2 * kPi)) > 0.1f;
        };
        const Node2D* player = vehicle.nearest_opponent();
        Vec2 to = player ? player->position - vehicle.position : Vec2{};
        bool near_player = player && to.length() < chase_range_;
        if (near_player && next_random() % 2 == 0) {
            real_t best = -2;
            for (real_t h : options) {
                if (!allowed(h)) continue;
                real_t score = Vec2{std::cos(h), std::sin(h)}.dot(to.normalized());
                if (score > best) {
                    best = score;
                    heading = h;
                }
            }
            return {heading, delay};
        }
        for (int tries = 0; tries < 8; ++tries) {
            real_t h = options[next_random() % 4];
            if (allowed(h)) {
                return {h, delay};
            }
        }
        return {heading, delay};
    }

    uint32_t rng_ = 1;
    bool seeded_ = false;
    real_t chase_range_ = 260;
};

// --- Waves (Town Sweep) ------------------------------------------------

// Waves of enemies, as Wave children each holding Spawn children. A wave
// starts `gap` seconds after all scheduled units have arrived and been
// destroyed. Clearing the last wave wins the game.
// Properties: first_delay, gap (seconds).
class Waves : public HudStatus {
public:
    Waves() : HudStatus("Waves") {}

    // The current wave (1-based; 0 before the first) and how many there are.
    int wave = 0;
    int wave_count() const { return static_cast<int>(waves_.size()); }

    std::string hud_text() const override { return status("WAVE"); }
    std::string summary_text() const override { return status("wave"); }
    void spawn_unit(const std::string& scene, Vec2 position, real_t heading_degrees);

protected:
    void _ready() override;
    void _exit_tree() override;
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
    std::vector<int> live_players_;
    int pending_spawns_ = 0;
    int connection_ = 0;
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
    }

    static constexpr double kWarning = 0.9;

protected:
    void _physics_process(double delta) override {
        // Waves adds the marker during its tick. Start the warning clock on
        // the next tick, as when markers were siblings of Waves.
        if (std::exchange(first_tick_, false)) return;
        age_ += delta;
        if (age_ < kWarning || is_queued_for_deletion()) return;
        static_cast<Waves*>(get_parent())->spawn_unit(scene_, position, heading_degrees_);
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
    bool first_tick_ = true;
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
    Events* events = find_events(get_tree());
    if (!events) {
        std::fprintf(stderr, "Waves requires an Events node\n");
        return;
    }
    connection_ = events->unit_destroyed.connect([this](const UnitDestroyed& event) {
        std::erase(live_players_, event.victim_id);
    });
    for (int i = 0; i < get_child_count(); ++i) {
        if (get_child(i)->is_in_group("wave")) waves_.push_back(get_child(i));
    }
    timer_ = first_delay_;
}

void Waves::_exit_tree() {
    if (Events* events = find_events(get_tree()); events && connection_) {
        events->unit_destroyed.disconnect(connection_);
    }
    connection_ = 0;
}

void Waves::spawn_unit(const std::string& scene, Vec2 position, real_t heading_degrees) {
    --pending_spawns_;
    SceneError error;
    std::unique_ptr<Node> unit = get_tree()->instantiate(scene, &error);
    if (!unit) {
        std::fprintf(stderr, "%s\n", error.to_string().c_str());
        return;
    }
    const int player_id = combat_player_id(*unit);
    if (player_id == 0 || !unit->set("position", Value::of(position)) ||
        !unit->set("heading_degrees", Value::of(heading_degrees))) {
        std::fprintf(stderr, "%s: wave unit must be a Player with a position and heading\n", scene.c_str());
        return;
    }
    live_players_.push_back(player_id);
    get_parent()->add_child(std::move(unit));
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
    if (!connection_) return;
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
                ++pending_spawns_;
                add_child<SpawnMarker>(spawn->position, spawn->scene, spawn->heading_degrees);
            }
            if (spawn->delay >= wave_time_) more = true;
        }
        spawning_ = more;
        return;
    }
    // Between waves: wait for the field to clear, then the gap.
    if (pending_spawns_ > 0 || !live_players_.empty()) {
        timer_ = gap_;
        return;
    }
    timer_ -= delta;
    if (timer_ > 0) return;
    if (current_ + 1 < static_cast<int>(waves_.size())) {
        start_wave(current_ + 1);
    } else if (match && current_ >= 0) {
        match->win();
    }
}

// The road surface and the plaza fountain, for a 720×480 town, using
// Town Sweep's previs palette (asphalt, plaza stone and fountain basin).
class Streets : public Node2D {
public:
    Streets() : Node2D("Streets") {}

protected:
    void _draw(Canvas& canvas) override {
        canvas.fill_rect({0, 0}, {720, 480}, Color{71, 75, 83, 255});
        // Tiled plaza island around the fountain, matching the 88×72 block grid.
        canvas.fill_rect({396, 204}, {88, 72}, Color{216, 204, 178, 255});
        canvas.stroke_rect({396, 204}, {88, 72}, Color{158, 149, 133, 255});
        for (real_t x = 410; x < 484; x += 14) {
            canvas.draw_line({x, 204}, {x, 276}, Color{196, 182, 153, 255});
        }
        for (real_t y = 218; y < 276; y += 14) {
            canvas.draw_line({396, y}, {484, y}, Color{196, 182, 153, 255});
        }
        canvas.fill_circle({440, 240}, 26, Color{207, 197, 176, 255});
        canvas.stroke_circle({440, 240}, 26, Color{165, 154, 132, 255});
        canvas.fill_circle({440, 240}, 21, Color{95, 169, 214, 255});
        canvas.fill_circle({437, 237}, 11, Color{143, 208, 240, 255});
        canvas.fill_circle({440, 240}, 4, Color{232, 246, 255, 255});
    }
};

// A Town Sweep powerup on the street. Only the player's tank can collect
// it; enemies driving over it do nothing. Optional `lifetime` (> 0)
// despawns an uncollected powerup with no effect. Give it a Sprite2D
// child named "Icon" for sheet art; without one it draws a fallback badge.
// Properties: kind ("rapid_fire", "triple_shot", or "repair"),
// interval_multiplier, projectile_count, spread_degrees, heal_amount,
// duration, lifetime.
class Powerup : public Area2D {
public:
    Powerup() : Area2D("Powerup") {
        collision_layer = kLayerPickup;
        collision_mask = kLayerPlayer | opponent_layers(0);
        add_child<CollisionShape2D>(Shape2D::circle(14));
    }

protected:
    void _ready() override {
        Node* node = get_node("Icon");
        icon_ = node ? node->as_sprite2d() : nullptr;
        body_entered.connect([this](Node2D* body) {
            if (is_queued_for_deletion() || !match_playing(get_tree())) return;
            if (!body->is_in_group("players")) return;
            ControlledVehicle* vehicle = as_controlled_vehicle(body);
            if (!vehicle) return;
            if (kind_ == "rapid_fire") {
                if (!vehicle->apply_fire_rate_boost(interval_multiplier_, duration_)) return;
            } else if (kind_ == "triple_shot") {
                Weapon weapon = vehicle->get_base_weapon();
                weapon.id = "triple_cannon";
                weapon.projectile_count = projectile_count_;
                weapon.spread_degrees = spread_degrees_;
                if (!vehicle->equip_temporary_weapon(weapon, duration_)) return;
            } else if (kind_ == "repair") {
                if (vehicle->heal(heal_amount_) <= 0) return;
            } else {
                return;
            }
            queue_free();
        });
    }

    void _physics_process(double delta) override {
        if (!match_playing(get_tree()) || is_queued_for_deletion()) return;
        if (lifetime_ > 0) {
            age_ += delta;
            if (age_ >= lifetime_) queue_free();
        }
    }

    void _process(double delta) override {
        bob_time_ += delta;
        if (icon_) icon_->position.y = static_cast<real_t>(std::sin(bob_time_ * 4.0)) * 3.0f;
    }

    void _draw(Canvas& canvas) override {
        if (icon_) return;
        real_t bob = static_cast<real_t>(std::sin(bob_time_ * 4.0)) * 3.0f;
        if (kind_ == "triple_shot") {
            canvas.stroke_circle({0, bob}, 15, Color{255, 190, 90, 180});
            canvas.fill_circle({0, bob}, 11, Color{200, 95, 45, 255});
            canvas.fill_circle({-5, bob}, 2.5f, Color{255, 240, 190, 255});
            canvas.fill_circle({0, bob - 4}, 2.5f, Color{255, 240, 190, 255});
            canvas.fill_circle({5, bob}, 2.5f, Color{255, 240, 190, 255});
            return;
        }
        if (kind_ == "repair") {
            canvas.stroke_circle({0, bob}, 15, Color{168, 245, 200, 200});
            canvas.fill_circle({0, bob}, 11, Color{46, 204, 113, 255});
            canvas.fill_rect({-6, bob - 2}, {12, 4}, Color{255, 255, 255, 255});
            canvas.fill_rect({-2, bob - 6}, {4, 12}, Color{255, 255, 255, 255});
            return;
        }
        canvas.stroke_circle({0, bob}, 15, Color{90, 220, 255, 160});
        canvas.fill_circle({0, bob}, 11, Color{35, 150, 210, 255});
        canvas.fill_rect({-6, bob - 2}, {12, 4}, Color{220, 250, 255, 255});
        canvas.fill_rect({-2, bob - 6}, {4, 12}, Color{220, 250, 255, 255});
    }

    bool _set(std::string_view key, const Value& value) override {
        if (key == "kind") {
            std::string k;
            if (!value.get(&k) || (k != "rapid_fire" && k != "triple_shot" && k != "repair")) return false;
            kind_ = std::move(k);
            return true;
        }
        if (key == "interval_multiplier") {
            double m = 0;
            if (!value.get(&m) || !std::isfinite(m) || !(m > 0.0 && m < 1.0)) return false;
            interval_multiplier_ = m;
            return true;
        }
        if (key == "projectile_count") {
            int c = 0;
            if (!value.get(&c) || c < 1) return false;
            projectile_count_ = c;
            return true;
        }
        if (key == "spread_degrees") {
            real_t s = 0;
            if (!value.get(&s) || !std::isfinite(s) || s < 0.0f || s >= 360.0f) return false;
            spread_degrees_ = s;
            return true;
        }
        if (key == "heal_amount") {
            int h = 0;
            if (!value.get(&h) || h <= 0) return false;
            heal_amount_ = h;
            return true;
        }
        if (key == "duration") {
            double d = 0;
            if (!value.get(&d) || !std::isfinite(d) || !(d > 0.0)) return false;
            duration_ = d;
            return true;
        }
        if (key == "lifetime") {
            double l = 0;
            if (!value.get(&l) || !std::isfinite(l) || !(l >= 0.0)) return false;
            lifetime_ = l;
            return true;
        }
        return Area2D::_set(key, value);
    }

private:
    std::string kind_ = "rapid_fire";
    double interval_multiplier_ = 0.45;
    int projectile_count_ = 3;
    real_t spread_degrees_ = 18.0f;
    int heal_amount_ = 40;
    double duration_ = 8.0;
    double lifetime_ = 0;
    double age_ = 0;
    double bob_time_ = 0;
    Sprite2D* icon_ = nullptr;
};

// Shows the player tank's active weapon powerup timers on the HUD by
// reading directly from the tank's simulation state.
class PowerupStatus : public HudStatus {
public:
    PowerupStatus() : HudStatus("PowerupStatus") {}

    std::string hud_text() const override { return format(true); }
    std::string summary_text() const override { return format(false); }

private:
    const ControlledVehicle* find_player_vehicle() const {
        SceneTree* tree = get_tree();
        if (!tree) return nullptr;
        for (Node* n : tree->get_nodes_in_group("players")) {
            if (const ControlledVehicle* v = as_controlled_vehicle(n)) return v;
        }
        return nullptr;
    }

    std::string format(bool upper) const {
        const ControlledVehicle* vehicle = find_player_vehicle();
        if (!vehicle) return {};
        std::string out;
        auto append = [&](const char* label, double seconds) {
            char part[32];
            std::snprintf(part, sizeof part, upper ? "%s %.1fS" : "%s %.1fs", label, seconds);
            if (!out.empty()) out += upper ? "  " : ", ";
            out += part;
        };
        if (vehicle->has_fire_rate_boost()) {
            append(upper ? "RAPID" : "rapid", vehicle->get_fire_rate_boost_remaining());
        }
        if (vehicle->has_temporary_weapon()) {
            const bool is_triple = vehicle->get_weapon().id == "triple_cannon";
            const char* label = upper ? (is_triple ? "TRIPLE" : "WEAPON")
                                      : (is_triple ? "triple" : "weapon");
            append(label, vehicle->get_temporary_weapon_remaining());
        }
        return out;
    }
};

}  // namespace

void register_town_sweep_types(NodeRegistry& registry) {
    registry.add<BotController>("BotController");
    registry.add<Streets>("Streets");
    registry.add<Waves>("Waves");
    registry.add<Wave>("Wave");
    registry.add<Spawn>("Spawn");
    registry.add<Powerup>("Powerup");
    registry.add<PowerupStatus>("PowerupStatus");
}

}  // namespace pocket

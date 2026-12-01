#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "engine/scene_file.h"
#include "engine/scene_tree.h"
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
// most towards it; otherwise at random. It aims at the nearest opponent
// and fires when the turret is lined up and it is within fire_range.
//
// Properties: seed (repeatable choices; derived from the vehicle's start
// position if not given), chase_range, fire_range.
class BotController : public Controller {
public:
    BotController() : Controller("BotController") {}

    void possessed(const ControlledVehicle& vehicle) override {
        if (!seeded_) {
            // No seed given: derive one from where it starts, so units from
            // the same scene file still choose differently.
            rng_ = static_cast<uint32_t>(vehicle.position.x * 73.0f) * 2654435761u ^
                   static_cast<uint32_t>(vehicle.position.y * 31.0f) * 40503u;
        }
        target_heading_ = vehicle.heading;
    }

    void respawned(const ControlledVehicle& vehicle) override { target_heading_ = vehicle.heading; }

    Drive drive(const ControlledVehicle& vehicle, double delta) override {
        decide_time_ -= delta;
        if (decide_time_ <= 0 || vehicle.is_on_wall()) choose_direction(vehicle);
        real_t diff = std::remainder(target_heading_ - vehicle.heading, 2 * kPi);
        Drive d;
        d.turn = std::clamp(diff * 4, -1.0f, 1.0f);
        d.drive = std::fabs(diff) < 0.3f ? 1.0f : 0.0f;  // turn on the spot first
        return d;
    }

    real_t aim_heading(const ControlledVehicle& vehicle) override {
        const Node2D* player = vehicle.nearest_opponent();
        if (!player) return vehicle.turret_heading;
        Vec2 to = player->position - vehicle.position;
        return std::atan2(to.y, to.x);
    }

    bool wants_fire(const ControlledVehicle& vehicle) override {
        const Node2D* player = vehicle.nearest_opponent();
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

    void choose_direction(const ControlledVehicle& vehicle) {
        decide_time_ = 1.0 + static_cast<double>(next_random() % 1500) / 1000.0;  // 1 to 2.5 s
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

void register_town_sweep_types(NodeRegistry& registry) {
    registry.add<BotController>("BotController");
    registry.add<Streets>("Streets");
    registry.add<Waves>("Waves");
    registry.add<Wave>("Wave");
    registry.add<Spawn>("Spawn");
}

}  // namespace pocket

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
#include "engine/trace.h"
#include "engine/value.h"
#include "features/navigation.h"
#include "features/vehicle_combat.h"
#include "game/common.h"
#include "game/scenes.h"

namespace pocket {

namespace {

constexpr real_t kPi = 3.14159265f;

// Road map for Town Sweep's 5×4 grid of street intersections.
class TownRoadMap : public NavMap {
public:
    TownRoadMap() : NavMap("TownRoadMap") {
        static constexpr real_t kCols[5] = {40, 200, 360, 520, 680};
        static constexpr real_t kRows[4] = {32, 170, 310, 448};
        for (int r = 0; r < 4; ++r) {
            for (int c = 0; c < 5; ++c) {
                graph_.add_node({kCols[c], kRows[r]});
            }
        }
        for (int r = 0; r < 4; ++r) {
            for (int c = 0; c < 5; ++c) {
                const NavNodeId id = r * 5 + c;
                if (c + 1 < 5) graph_.add_bidirectional_edge(id, id + 1);
                if (r + 1 < 4) graph_.add_bidirectional_edge(id, id + 5);
            }
        }
        graph_.rebuild_components();
    }

    const NavGraph* get_nav_graph() const override { return &graph_; }
    const RoadGraph& graph() const { return graph_; }

private:
    RoadGraph graph_;
};

// A bot that drives Town Sweep's street network with tactical intent
// (flanking, intercepting, or holding street standoff angles around the
// opponent), rather than bumping randomly into city blocks.
//
// Properties: seed, chase_range (< 0 pursues anywhere in town), role
// ("flank", "intercept", or "standoff"), fire_range.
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
        if (!role_set_) {
            const uint32_t pick = next_random() % 3;
            role_ = pick == 0 ? Role::Flank : (pick == 1 ? Role::Intercept : Role::Standoff);
        }
        last_goal_node_ = kInvalidNavNode;
    }

protected:
    bool _set(std::string_view key, const Value& value) override {
        if (key == "seed") return seeded_ = value.get(&rng_);
        if (key == "chase_range") return value.get(&chase_range_);
        if (key == "role") {
            std::string r;
            if (!value.get(&r)) return false;
            if (r == "flank") {
                role_ = Role::Flank;
            } else if (r == "intercept") {
                role_ = Role::Intercept;
            } else if (r == "standoff") {
                role_ = Role::Standoff;
            } else {
                return false;
            }
            role_set_ = true;
            return true;
        }
        return BotVehicleController::_set(key, value);
    }

private:
    enum class Role { Flank, Intercept, Standoff };

    // A small deterministic generator (xorshift32).
    uint32_t next_random() {
        if (rng_ == 0) rng_ = 0x9e3779b9u;
        rng_ ^= rng_ << 13;
        rng_ ^= rng_ >> 17;
        rng_ ^= rng_ << 5;
        if (SceneTree* tree = get_tree(); tree && tree->sim_trace) {
            tree->sim_trace->value(rng_);
        }
        return rng_;
    }

    NavNodeId pick_patrol_node(const NavGraph& graph, NavNodeId my_node) {
        const int count = graph.get_node_count();
        if (count <= 0) return kInvalidNavNode;
        NavNodeId chosen = static_cast<NavNodeId>(next_random() % static_cast<uint32_t>(count));
        for (int tries = 0; tries < 6; ++tries) {
            if (chosen != my_node && chosen != last_goal_node_) break;
            chosen = static_cast<NavNodeId>(next_random() % static_cast<uint32_t>(count));
        }
        return chosen;
    }

    NavNodeId pick_tactical_node(const NavGraph& graph, const ControlledVehicle& vehicle,
                                 const Node2D& opp, MoveStatus last_status) {
        const NavNodeId my_node = graph.find_nearest_node(vehicle.position);
        const NavNodeId opp_node = graph.find_nearest_node(opp.position);
        if (opp_node == kInvalidNavNode) return my_node;

        std::vector<NavEdge> adj;
        graph.get_neighbors(opp_node, adj);
        if (role_ == Role::Intercept) {
            if (my_node != opp_node && last_status != MoveStatus::Blocked) return opp_node;
            // Already at the opponent's intersection or blocked: pick a side approach.
        }

        const bool avoid_current = (last_status == MoveStatus::Arrived || last_status == MoveStatus::Blocked);
        Vec2 opp_fwd{1, 0};
        bool has_opp_heading = false;
        if (const ControlledVehicle* opp_veh = as_controlled_vehicle(&opp)) {
            opp_fwd = {std::cos(opp_veh->heading), std::sin(opp_veh->heading)};
            has_opp_heading = true;
        }

        NavNodeId best = kInvalidNavNode;
        real_t best_score = -1e9f;
        for (const NavEdge& edge : adj) {
            const NavNodeId cand = edge.to;
            if (avoid_current && (cand == my_node || cand == last_goal_node_) && adj.size() > 1) {
                continue;
            }
            const Vec2 cand_pos = graph.get_node_position(cand);
            const real_t dist_self = (cand_pos - vehicle.position).length();
            real_t score = -dist_self * 0.25f;

            if (role_ == Role::Flank && has_opp_heading) {
                const Vec2 from_opp = (cand_pos - opp.position).normalized();
                const real_t front_align = opp_fwd.dot(from_opp);
                // Strongly prefer side or rear streets over driving straight down the player's barrel.
                score -= front_align * 120.0f;
            } else if (role_ == Role::Standoff) {
                const real_t dist_opp = (cand_pos - opp.position).length();
                score -= std::fabs(dist_opp - 160.0f) * 0.6f;
            }
            if (cand == my_node) score -= 40.0f;
            if (score > best_score) {
                best_score = score;
                best = cand;
            }
        }
        return best != kInvalidNavNode ? best : opp_node;
    }

    MoveOrder choose_move_order(const ControlledVehicle& vehicle, MoveStatus last_status) override {
        const NavGraph* graph = find_nav_graph(get_tree());
        const Node2D* opp = vehicle.nearest_opponent();
        const bool can_pursue =
            opp && (chase_range_ < 0.0f || (opp->position - vehicle.position).length() <= chase_range_);

        if (!graph) {
            if (can_pursue) return {opp->position, true, 0.5};
            return {{}, false, 0.5};
        }

        const NavNodeId my_node = graph->find_nearest_node(vehicle.position);
        const NavNodeId goal = can_pursue ? pick_tactical_node(*graph, vehicle, *opp, last_status)
                                          : pick_patrol_node(*graph, my_node);
        if (goal == kInvalidNavNode) return {{}, false, 0.5};
        last_goal_node_ = goal;
        return {graph->get_node_position(goal), true, can_pursue ? 1.0 : 1.5};
    }

    uint32_t rng_ = 1;
    bool seeded_ = false;
    bool role_set_ = false;
    Role role_ = Role::Flank;
    NavNodeId last_goal_node_ = kInvalidNavNode;
    real_t chase_range_ = -1.0f;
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
    get_tree()->audio().play("res://assets/sfx/warning.wav", 0.35f);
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
    void _ready() override {
        if (!road_map_) road_map_ = add_child<TownRoadMap>();
    }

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

        if (road_map_ && get_tree() && get_tree()->debug_collisions) {
            const RoadGraph& graph = road_map_->graph();
            const Color road_color{80, 220, 255, 180};
            for (int i = 0; i < graph.get_node_count(); ++i) {
                const Vec2 a = graph.get_node_position(i);
                for (const NavEdge& edge : graph.edges_from(i)) {
                    if (edge.to > i) {
                        canvas.draw_line(a, graph.get_node_position(edge.to), road_color);
                    }
                }
                canvas.fill_circle(a, 4.0f, road_color);
            }
        }
    }

private:
    TownRoadMap* road_map_ = nullptr;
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
            get_tree()->audio().play("res://assets/sfx/item-get.wav", 0.55f);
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

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "engine/online/server_session.h"
#include "engine/physics/area_2d.h"
#include "engine/physics/collision_shape_2d.h"
#include "engine/scene_file.h"
#include "engine/scene_tree.h"
#include "engine/sprite_2d.h"
#include "engine/trace.h"
#include "engine/value.h"
#include "features/auto_keys.h"
#include "features/navigation.h"
#include "features/vehicle_combat.h"
#include "game/common.h"
#include "game/scenes.h"
#include "game/town_net.h"
#include "game/town_session.h"

namespace pocket {

namespace {

constexpr real_t kPi = 3.14159265f;

// Road map for Town Sweep's 5Ã—4 grid of street intersections.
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

bool is_repair(const Node2D& item);

// A bot that drives Town Sweep's street network with tactical intent
// (flanking, intercepting, or holding street standoff angles around the
// opponent), rather than bumping randomly into city blocks.
//
// Properties: seed, chase_range (< 0 pursues anywhere in town), role
// ("flank", "intercept", "standoff" or "hunt"), and the kit's fire_range and
// fixed_gun. "hunt" plays as the player's side does: it also collects items
// and takes cover.
class BotController : public BotVehicleController {
public:
    explicit BotController(bool simulation_bot = true)
        : BotVehicleController("BotController"), simulation_bot_(simulation_bot) {}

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
            } else if (r == "hunt") {
                role_ = Role::Hunt;
            } else {
                return false;
            }
            role_set_ = true;
            return true;
        }
        return BotVehicleController::_set(key, value);
    }

private:
    enum class Role { Flank, Intercept, Standoff, Hunt };

    // A small deterministic generator (xorshift32).
    uint32_t next_random() {
        if (rng_ == 0) rng_ = 0x9e3779b9u;
        rng_ ^= rng_ << 13;
        rng_ ^= rng_ >> 17;
        rng_ ^= rng_ << 5;
        if (SceneTree* tree = get_tree(); simulation_bot_ && tree && tree->sim_trace) {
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

    const ControlledVehicle* find_nearest_vehicle(const ControlledVehicle& vehicle, bool teammate,
                                                  const ControlledVehicle* partner) const {
        const ControlledVehicle* best = nullptr;
        real_t best_cost = 0;
        for (Node* node : get_tree()->get_nodes_in_group("vehicles")) {
            const ControlledVehicle* other = as_controlled_vehicle(node);
            if (other == &vehicle || (other->get_team() == vehicle.get_team()) != teammate || !other->visible ||
                other->get_health() <= 0) {
                continue;
            }
            const real_t cost = get_shared_distance(vehicle, partner, other->position);
            if (best && cost >= best_cost) continue;
            best = other;
            best_cost = cost;
        }
        return best;
    }

    // How far away something is, and further if the partner is nearer to it.
    static real_t get_shared_distance(const ControlledVehicle& vehicle, const ControlledVehicle* partner, Vec2 at) {
        const real_t distance = (at - vehicle.position).length();
        return partner && (at - partner->position).length() < distance ? distance + kLeaveToPartner : distance;
    }

    // Take cover after a hit, collect what is near (or a repair from
    // anywhere), or go to a corner with a shot at an opponent. It shares the
    // work with a partner, bot or human, by what it sees of them: where they
    // are and where they are going.
    MoveOrder choose_hunt_order(const NavGraph& graph, const ControlledVehicle& vehicle) {
        const ControlledVehicle* partner = find_nearest_vehicle(vehicle, true, nullptr);
        const ControlledVehicle* opponent = find_nearest_vehicle(vehicle, false, partner);
        // How much a corner would double up on the partner: the same place,
        // or the same side of the opponent.
        auto get_overlap = [&](Vec2 at) {
            if (!partner) return 0.0f;
            const Vec2 going = partner->position + partner->velocity;  // in a second
            const real_t distance = std::min((at - partner->position).length(), (at - going).length());
            real_t overlap = std::max(0.0f, kKeepApart - distance);
            if (opponent) {
                const Vec2 mine = (at - opponent->position).normalized();
                const Vec2 theirs = (going - opponent->position).normalized();
                overlap += kOtherSide * mine.dot(theirs);
            }
            return overlap;
        };
        const bool hit = vehicle.get_health() < last_health_;
        const bool hurt = vehicle.get_health() * 2 <= vehicle.get_max_health();
        last_health_ = vehicle.get_health();
        auto nearest = [&](auto accepts, real_t variety) {
            NavNodeId best = kInvalidNavNode;
            real_t best_cost = 0;
            for (NavNodeId corner = 0; corner < graph.get_node_count(); ++corner) {
                const Vec2 at = graph.get_node_position(corner);
                const real_t cost = (at - vehicle.position).length() + get_overlap(at) +
                                    variety * static_cast<real_t>(next_random() % 100) / 100;
                if ((best != kInvalidNavNode && cost >= best_cost) || !accepts(at)) continue;
                best = corner;
                best_cost = cost;
            }
            return best;
        };
        if (hit && next_random() % 2 == 0) {
            const NavNodeId cover = nearest([&](Vec2 at) { return count_lines_to(vehicle, at) == 0; }, 0);
            if (cover != kInvalidNavNode) return {graph.get_node_position(cover), true, 1.2, false, false};
        }
        const Node2D* item = nullptr;
        real_t item_distance = 0;
        for (Node* node : get_tree()->get_nodes_in_group("town_items")) {
            const auto* other = static_cast<const Node2D*>(node);
            const bool repair = is_repair(*other);
            if (!other->visible || (repair && vehicle.get_health() >= vehicle.get_max_health())) continue;
            // Items are collected on the way in. One it is on already did
            // nothing for it.
            if ((other->position - vehicle.position).length() < kOnItem) continue;
            const real_t distance = get_shared_distance(vehicle, partner, other->position);
            const real_t range = !opponent || (repair && hurt) ? 1000.0f : 200.0f;
            if (distance >= range || (item && distance >= item_distance)) continue;
            item = other;
            item_distance = distance;
        }
        if (item) return {item->position, true, 2.0, true, !hurt};
        if (!opponent) return {graph.get_node_position(pick_patrol_node(graph, kInvalidNavNode)), true, 1.5};
        // Rather wait out of sight, one street from where it is, but not for
        // long: it may be waiting too.
        const uint64_t now = get_tree()->get_physics_tick();
        const uint64_t second = static_cast<uint64_t>(get_tree()->get_physics_ticks_per_second());
        if (now >= wait_until_ + kAttackSeconds * second) wait_until_ = now + (2 + next_random() % 3) * second;
        const bool attack = now >= wait_until_;
        NavNodeId corner = kInvalidNavNode;
        if (!attack) {
            corner = nearest([&](Vec2 at) {
                const real_t distance = (at - opponent->position).length();
                return distance > 80 && distance < 260 && count_lines_to(vehicle, at) == 0;
            }, 120);
        }
        if (corner == kInvalidNavNode) {
            corner = nearest([&](Vec2 at) {
                Vec2 aim;
                return (at - opponent->position).length() > 100 && find_shot(vehicle, at, *opponent, &aim);
            }, 120);
        }
        if (corner == kInvalidNavNode) corner = graph.find_nearest_node(opponent->position);
        return {graph.get_node_position(corner), true, 1.0, false, true, !attack};
    }

    MoveOrder choose_move_order(const ControlledVehicle& vehicle, MoveStatus last_status) override {
        const NavGraph* graph = find_nav_graph(get_tree());
        const Node2D* opp = vehicle.nearest_opponent();
        if (role_ == Role::Hunt && graph && graph->get_node_count() > 0) {
            return choose_hunt_order(*graph, vehicle);
        }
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

    // Sharing the work with a partner, in pixels of detour.
    static constexpr real_t kLeaveToPartner = 150;
    static constexpr real_t kKeepApart = 200;
    static constexpr real_t kOtherSide = 100;
    static constexpr uint64_t kAttackSeconds = 5;
    static constexpr real_t kOnItem = 30;  // the item and the tank overlap

    bool simulation_bot_;  // external input decisions are not agreed simulation samples
    void _save_state(StateBuffer& out) const override {
        if (!simulation_bot_) return;  // the wingman's thinking is not simulation state
        BotVehicleController::_save_state(out);
        out.put(rng_);
        out.put(last_goal_node_);
        out.put(last_health_);
        out.put(wait_until_);
    }

    void _load_state(StateBuffer& in) override {
        if (!simulation_bot_) return;
        BotVehicleController::_load_state(in);
        in.get(rng_);
        in.get(last_goal_node_);
        in.get(last_health_);
        in.get(wait_until_);
    }

    uint32_t rng_ = 1;
    bool seeded_ = false;
    bool role_set_ = false;
    Role role_ = Role::Flank;
    NavNodeId last_goal_node_ = kInvalidNavNode;
    real_t chase_range_ = -1.0f;
    int last_health_ = 0;  // when it last chose, hunting
    uint64_t wait_until_ = 0;  // then it attacks for a while
};

// --- Waves (Town Sweep) ------------------------------------------------

// Waves of enemies, as Wave children each holding Spawn children. A wave
// starts `gap` seconds after all scheduled units have arrived and been
// destroyed. Clearing the last wave wins the game.
// Properties: first_delay, gap (seconds).
class Waves : public HudStatus {
public:
    Waves() : HudStatus("Waves") { add_to_group("town_waves"); }

    // The current wave (1-based; 0 before the first) and how many there are.
    int wave = 0;
    int wave_count() const { return static_cast<int>(waves_.size()); }

    std::string hud_text() const override { return status("WAVE"); }
    std::string summary_text() const override { return status("wave"); }
    void spawn_unit(const std::string& scene, Vec2 position, real_t heading_degrees);

    // Only used while assembling a town, before either node enters the tree.
    bool use_pattern(Waves& pattern) {
        if (pattern.get_child_count() == 0) return false;
        for (int i = 0; i < pattern.get_child_count(); ++i) {
            if (!pattern.get_child(i)->is_in_group("wave")) return false;
        }
        while (get_child_count() > 0) remove_child(get_child(0));
        while (pattern.get_child_count() > 0) add_child(pattern.remove_child(pattern.get_child(0)));
        first_delay_ = pattern.first_delay_;
        gap_ = pattern.gap_;
        return true;
    }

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
        if (get_tree()->is_predicting() || std::exchange(first_tick_, false)) return;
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
    Node* player = get_parent()->add_child(std::move(unit));
    if (auto* body = as_controlled_vehicle(player->get_node("Body"))) body->unit_scene = scene;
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
    // Waves, spawns and their announcements advance only on agreed ticks.
    if (!connection_ || get_tree()->is_predicting()) return;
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

// The road surface and the plaza fountain, for a 720Ã—480 town, using
// Town Sweep's previs palette (asphalt, plaza stone and fountain basin).
class Streets : public Node2D {
public:
    Streets() : Node2D("Streets") {}

protected:
    void _ready() override {
        if (!road_map_) road_map_ = add_child<TownRoadMap>();
    }

    void _draw(Canvas& canvas) override {
        canvas.fill_rect({0, 0}, {720, 480}, surface_);
        if (show_fountain_) draw_fountain(canvas);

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

    bool _set(std::string_view key, const Value& value) override {
        if (key == "surface") return value.get(&surface_);
        if (key == "show_fountain") return value.get(&show_fountain_);
        return Node2D::_set(key, value);
    }

private:
    void draw_fountain(Canvas& canvas) const {
        // Tiled plaza island around the fountain, matching the 88Ã—72 block grid.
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

    TownRoadMap* road_map_ = nullptr;
    Color surface_{71, 75, 83, 255};
    bool show_fountain_ = true;
};

// A layout changes the shared street grid's art and the Waves' own spawn
// pattern. Geometry and pickup rules still come from the standalone arena.
class TownLayout : public Node {
public:
    TownLayout() : Node("TownLayout") { add_to_group("town_layout"); }

    bool apply_to(Node& arena) {
        Node* streets = arena.get_node("Streets");
        Node* waves = arena.get_node("Waves");
        Node* pattern = get_node("Waves");
        Node* landmark = get_node("Landmark");
        if (!streets || !waves || !waves->is_in_group("town_waves") ||
            !pattern || !pattern->is_in_group("town_waves") || !landmark ||
            sheet_.empty() || frames_.size() != kBlockCount) return false;

        Value surface;
        surface.type = Value::Type::Color;
        surface.color = surface_;
        Value no_fountain;
        no_fountain.type = Value::Type::Bool;
        if (!streets->set("surface", surface) || !streets->set("show_fountain", no_fountain)) return false;

        for (size_t i = 0; i < kBlockCount; ++i) {
            Node* sprite = arena.get_node("Block" + std::to_string(i + 1) + "/Sprite");
            if (!sprite || !sprite->as_sprite2d()) return false;
            sprite->as_sprite2d()->texture = sheet_;
            sprite->as_sprite2d()->frame = frames_[i] - '0';
        }
        Node* sprite = landmark->get_node("Sprite");
        if (!sprite || !sprite->as_sprite2d()) return false;
        sprite->as_sprite2d()->texture = sheet_;
        arena.add_child(remove_child(landmark));
        return static_cast<Waves*>(waves)->use_pattern(*static_cast<Waves*>(pattern));
    }

protected:
    bool _set(std::string_view key, const Value& value) override {
        if (key == "block_sheet") return value.get(&sheet_);
        if (key == "block_frames") {
            return value.get(&frames_) && frames_.size() == kBlockCount &&
                   frames_.find_first_not_of("01234567") == std::string::npos;
        }
        if (key == "surface") return value.get(&surface_);
        return Node::_set(key, value);
    }

private:
    static constexpr size_t kBlockCount = 11;
    std::string sheet_;
    std::string frames_;
    Color surface_{71, 75, 83, 255};
};

// Plays the local tank when the tree's autoplay is on: it asks the bot that
// drives the enemies what to do, and presses the player's own keys for it.
class TownAutopilot : public Node {
public:
    TownAutopilot() : Node("TownAutopilot") {}

protected:
    void _ready() override {
        bot_ = add_child<BotController>(false);
        Value role;
        role.type = Value::Type::String;
        role.string = "hunt";
        bot_->set("role", role);
        Value fixed_gun;
        fixed_gun.type = Value::Type::Bool;
        fixed_gun.boolean = true;
        bot_->set("fixed_gun", fixed_gun);
        // Another game each time, and the same one from a recording.
        bot_->set("seed", Value::of(static_cast<double>(1 + get_tree()->get_physics_tick() % 1000000)));
    }

    void _process(double delta) override {
        SceneTree& tree = *get_tree();
        const TownNetSession* net = find_town_net_session(&tree);
        const TownClient* client = net ? net->client() : nullptr;
        const Match* match = find_match(&tree);
        const ControlledVehicle* tank = nullptr;
        if ((!client || client->is_welcomed()) && match && match->is_playing()) {
            tank = find_tank(tree, client ? client->get_local_slot() : 0);
        }
        if (tank && tank != tank_) bot_->possessed(*tank);
        tank_ = tank;

        const Drive want = tank ? bot_->drive(*tank, delta) : Drive{};
        Input& input = tree.input();
        keys_.hold(input, "move_left", want.turn < -kTurnKey);
        keys_.hold(input, "move_right", want.turn > kTurnKey);
        keys_.hold(input, "move_up", want.drive > 0);
        keys_.hold(input, "move_down", want.drive < 0);
        keys_.hold(input, "fire", tank && bot_->wants_fire(*tank));

        // The results stay up for a while. The host starts the next tour.
        const bool over = match && !match->is_playing() && match->auto_reload && (!client || net->is_hosting());
        over_time_ = over ? over_time_ + delta : 0;
        if (over_time_ > kResultsSeconds) keys_.tap(input, "restart");
    }

private:
    static constexpr real_t kTurnKey = 0.25f;  // of full steering; below this the keys stay up
    static constexpr double kResultsSeconds = 4;

    static const ControlledVehicle* find_tank(SceneTree& tree, int slot) {
        const auto crews = tree.get_nodes_in_group("town_crew");
        if (crews.empty()) return nullptr;
        const auto* tank = as_controlled_vehicle(crews.front()->get_node(slot == 0 ? "You/Tank" : "Wingman/Tank"));
        return tank && tank->visible ? tank : nullptr;
    }

    BotController* bot_ = nullptr;
    const ControlledVehicle* tank_ = nullptr;
    AutoKeys keys_;
    double over_time_ = 0;
};

class TownStop : public Node {
public:
    TownStop() : Node("TownStop") { add_to_group("town_stop"); }
    std::string title;
    std::string layout;

protected:
    bool _set(std::string_view key, const Value& value) override {
        if (key == "title") return value.get(&title) && !title.empty();
        if (key == "layout") return value.get(&layout);
        return Node::_set(key, value);
    }
};

class TownStatus : public HudStatus {
public:
    TownStatus(size_t number, size_t count, const std::string& title)
        : HudStatus("TownStatus"),
          status_(std::to_string(number) + "/" + std::to_string(count) + " " + title) {}
    std::string hud_text() const override { return "TOWN " + status_; }
    std::string summary_text() const override { return "town " + status_; }

private:
    std::string status_;
};

// The current arena is one subtree: retiring it also retires its camera,
// enemies, shots and pickups. Only the score, remaining lives, and completed
// town results carry on.
class TownTour : public Node {
public:
    TownTour() : Node("TownTour") {}

    size_t index() const { return current_; }
    const std::vector<TownResult>& results() const { return results_; }

    void add_result(TownResult result) {
        for (TownResult& existing : results_) {
            if (existing.town_index == result.town_index) {
                existing = std::move(result);
                return;
            }
        }
        results_.push_back(std::move(result));
    }

    void clear_results() { results_.clear(); }

    bool enter_replica(size_t index) {
        if (index >= stops_.size()) return false;
        auto arena = build_town(index);
        if (!arena) return false;
        if (active_) remove_child(active_);
        current_ = index;
        enter_town(std::move(arena));
        return true;
    }

protected:
    bool _set(std::string_view key, const Value& value) override {
        if (key == "arena") return value.get(&arena_file_) && !arena_file_.empty();
        if (key == "clear_delay") {
            return value.get(&clear_delay_) && std::isfinite(clear_delay_) && clear_delay_ >= 0;
        }
        return Node::_set(key, value);
    }

    void _ready() override {
        add_child<TourResultsOverlay>(this);
        if (get_tree()->autoplay) add_child<TownAutopilot>();
        for (int i = 0; i < get_child_count(); ++i) {
            Node* child = get_child(i);
            if (child->is_in_group("town_stop")) stops_.push_back(static_cast<TownStop*>(child));
        }
        if (stops_.empty()) {
            std::fprintf(stderr, "TownTour needs at least one TownStop\n");
            trigger_back(get_tree());
        } else if (auto first = build_town(0)) {
            enter_town(std::move(first));
            if (auto* net = find_town_net_session(get_tree())) net->enter_match(*get_tree());
        } else {
            trigger_back(get_tree());
        }
    }

    void _exit_tree() override {
        if (auto* net = find_town_net_session(get_tree())) net->leave_match(*get_tree());
    }

    void _physics_process(double delta) override {
        if (get_tree()->is_predicting()) return;  // town changes are never predicted
        if (pending_) {
            // queue_free retired the old subtree at the end of the last tick.
            ++current_;
            enter_town(std::move(pending_));
            return;
        }
        Match* match = find_match(get_tree());
        if (!active_ || !match) return;
        if (match->is_playing()) {
            town_elapsed_ += delta;
            return;
        }
        if (match->phase == Match::Phase::Lost) {
            match->auto_reload = true;
            return;
        }
        if (!current_town_recorded_ && current_ < stops_.size()) {
            const int score = find_score(get_tree()) ? find_score(get_tree())->score : 0;
            add_result(TownResult{
                static_cast<uint32_t>(current_),
                stops_[current_]->title,
                std::max(0, score - town_start_points_),
                town_elapsed_,
                p1_kills_,
                p2_kills_,
            });
            current_town_recorded_ = true;
        }
        if (current_ + 1 >= stops_.size() || next_failed_) return;
        if (remaining_ < 0) remaining_ = clear_delay_;
        remaining_ -= delta;
        if (remaining_ > 0) return;

        pending_ = build_town(current_ + 1);
        if (!pending_) {
            next_failed_ = true;
            match->auto_reload = true;
            return;
        }
        if (const Score* score = find_score(get_tree())) points_ = score->score;
        if (const Lives* lives = find_lives(get_tree())) lives_ = lives->lives;
        active_->queue_free();
        active_ = nullptr;
    }

private:
    class TourResultsOverlay final : public CanvasLayer {
    public:
        explicit TourResultsOverlay(TownTour* owner) : owner_(owner) {
            set_name("TourResultsOverlay");
            layer = 50;
        }

    protected:
        void _draw(Canvas& canvas) override {
            SceneTree* tree = get_tree();
            if (!tree || !owner_ || owner_->results().empty()) return;
            const Match* match = find_match(tree);
            if (!match || match->is_playing()) return;

            const auto& rows = owner_->results();
            constexpr real_t kBoxX = 96.0f;
            constexpr real_t kBoxY = 296.0f;
            constexpr real_t kBoxW = 528.0f;
            const real_t box_h = 34.0f + 22.0f * static_cast<real_t>(rows.size());
            canvas.fill_rect({kBoxX, kBoxY}, {kBoxW, box_h}, Color{10, 12, 20, 205});
            canvas.stroke_rect({kBoxX, kBoxY}, {kBoxW, box_h}, Color{80, 110, 145, 255});
            canvas.draw_text({kBoxX + 14.0f, kBoxY + 10.0f}, "TOWN RESULTS", Color{120, 235, 255, 255}, 1);

            for (size_t i = 0; i < rows.size(); ++i) {
                const TownResult& r = rows[i];
                const int secs = std::max(0, static_cast<int>(std::lround(r.duration_seconds)));
                char line[128];
                std::snprintf(line, sizeof line, "%u. %-14.14s +%4d  %d:%02d  P1 %2d  P2 %2d",
                              r.town_index + 1, r.title.c_str(), r.points_earned,
                              secs / 60, secs % 60, r.p1_kills, r.p2_kills);
                canvas.draw_text({kBoxX + 14.0f, kBoxY + 30.0f + static_cast<real_t>(i) * 22.0f},
                                 line, Color{241, 236, 223, 255}, 1);
            }
        }

    private:
        TownTour* owner_ = nullptr;
    };

    std::unique_ptr<Node> build_town(size_t index) {
        SceneError error;
        auto arena = get_tree()->instantiate(arena_file_, &error);
        if (!arena) {
            std::fprintf(stderr, "%s\n", error.to_string().c_str());
            return nullptr;
        }
        const TownStop& stop = *stops_[index];
        if (!stop.layout.empty()) {
            auto layout = get_tree()->instantiate(stop.layout, &error);
            if (!layout) {
                std::fprintf(stderr, "%s\n", error.to_string().c_str());
                return nullptr;
            }
            if (!layout->is_in_group("town_layout") || !static_cast<TownLayout*>(layout.get())->apply_to(*arena)) {
                std::fprintf(stderr, "%s: incomplete town layout or incompatible arena\n", stop.layout.c_str());
                return nullptr;
            }
        }

        Node* match = arena->get_node("Match");
        if (!match || !match->is_in_group("match")) {
            std::fprintf(stderr, "%s: TownTour arena needs a Match node\n", arena_file_.c_str());
            return nullptr;
        }
        const bool last = index + 1 == stops_.size();
        static_cast<Match*>(match)->auto_reload = last;
        if (last && stops_.size() > 1) {
            Value banner;
            banner.type = Value::Type::String;
            banner.string = "TOUR CLEAR";
            match->set("win_text", banner);
        }
        arena->add_to_group("vehicle_world");
        arena->add_child<TownStatus>(index + 1, stops_.size(), stop.title);
        return arena;
    }

    void enter_town(std::unique_ptr<Node> arena) {
        active_ = add_child(std::move(arena));
        if (current_ > 0) {
            if (Score* score = find_score(get_tree())) score->score = points_;
            // A fresh tank and one replacement life, up to the town's starting limit.
            if (Lives* lives = find_lives(get_tree())) lives->lives = std::min(lives->lives, lives_ + 1);
        }
        town_elapsed_ = 0;
        p1_kills_ = 0;
        p2_kills_ = 0;
        current_town_recorded_ = false;
        town_start_points_ = find_score(get_tree()) ? find_score(get_tree())->score : 0;
        const auto* p1 = as_controlled_vehicle(active_->get_node("Crew/You/Tank"));
        const auto* p2 = as_controlled_vehicle(active_->get_node("Crew/Wingman/Tank"));
        p1_owner_id_ = p1 ? p1->get_owner_id() : 0;
        p2_owner_id_ = p2 ? p2->get_owner_id() : 0;
        if (Events* events = find_events(get_tree())) {
            events->unit_destroyed.connect([this](const UnitDestroyed& e) {
                if (e.victim_team != 0 && e.attacker_team == 0) {
                    if (p2_owner_id_ != 0 && e.attacker_id == p2_owner_id_) ++p2_kills_;
                    else ++p1_kills_;
                }
            });
        }
        if (Match* match = find_match(get_tree())) match->announce(stops_[current_]->title, 1.4);
        remaining_ = -1;
    }

    std::string arena_file_ = "res://scenes/towns/old_town.scene";
    std::vector<TownStop*> stops_;
    std::vector<TownResult> results_;
    std::unique_ptr<Node> pending_;
    Node* active_ = nullptr;
    size_t current_ = 0;
    int points_ = 0;
    int lives_ = 0;
    double clear_delay_ = 2.0;
    double remaining_ = -1;
    double town_elapsed_ = 0;
    int town_start_points_ = 0;
    int p1_kills_ = 0;
    int p2_kills_ = 0;
    int p1_owner_id_ = 0;
    int p2_owner_id_ = 0;
    bool current_town_recorded_ = false;
    bool next_failed_ = false;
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
        add_to_group("town_items");
        add_to_group("powerups");
        collision_layer = kLayerPickup;
        collision_mask = kLayerPlayer | opponent_layers(0);
        add_child<CollisionShape2D>(Shape2D::circle(14));
    }

    const std::string& get_kind() const { return kind_; }

protected:
    void _ready() override {
        Node* node = get_node("Icon");
        icon_ = node ? node->as_sprite2d() : nullptr;
        body_entered.connect([this](Node2D* body) {
            if (is_in_group("server_confirmed")) return;
            if (is_queued_for_deletion() || collected_ || !match_playing(get_tree())) return;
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
            SceneTree* tree = get_tree();
            if (tree->allows(Feedback::Responsive)) tree->audio().play("res://assets/sfx/item-get.wav", 0.55f);
            if (tree->is_predicting()) {
                collected_ = true;  // applied, but it stays until agreed
                return;
            }
            queue_free();
        });
    }

    void _save_state(StateBuffer& out) const override {
        Area2D::_save_state(out);
        out.put(collected_);
        out.put(age_);
    }

    void _load_state(StateBuffer& in) override {
        Area2D::_load_state(in);
        in.get(collected_);
        in.get(age_);
    }

    void _physics_process(double delta) override {
        if (!match_playing(get_tree()) || is_queued_for_deletion() || get_tree()->is_predicting()) return;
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
    bool collected_ = false;  // in a predicted tick
    double bob_time_ = 0;
    Sprite2D* icon_ = nullptr;
};

bool is_repair(const Node2D& item) {
    return item.is_in_group("powerups") && static_cast<const Powerup&>(item).get_kind() == "repair";
}

// Shows the player tank's active weapon powerup timers on the HUD by
// reading directly from the tank's simulation state.
class PowerupStatus : public HudStatus {
public:
    explicit PowerupStatus(bool wingman = false) : HudStatus("PowerupStatus"), wingman_(wingman) {}

    std::string hud_text() const override { return format(true); }
    std::string summary_text() const override { return format(false); }

private:
    bool wingman_;

    const ControlledVehicle* find_player_vehicle() const {
        SceneTree* tree = get_tree();
        if (!tree) return nullptr;
        for (Node* n : tree->get_nodes_in_group("players")) {
            if (n->is_in_group("wingman") != wingman_) continue;
            if (const ControlledVehicle* v = as_controlled_vehicle(n)) return v;
        }
        return nullptr;
    }

    std::string format(bool upper) const {
        const ControlledVehicle* vehicle = find_player_vehicle();
        if (!vehicle) return {};
        std::string out;
        if (wingman_) out = "P2 HP " + std::to_string(vehicle->get_health());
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

// Instances the same authored player for both slots. The bot is an input
// source alongside the players, never the controller possessed by P2's tank.
class TownPlayers : public Node {
public:
    TownPlayers() : Node("TownPlayers") { add_to_group("town_crew"); }

    PlayerInput collect_slot(int slot) const {
        const auto* tank = as_controlled_vehicle(get_node(slot == 0 ? "You/Tank" : "Wingman/Tank"));
        return tank ? read_player_input(*get_tree(), *tank) : PlayerInput{};
    }

    PlayerInput collect_local() const { return collect_slot(0); }

    PlayerInput collect_remote() const {
        const auto* tank = as_controlled_vehicle(get_node("Wingman/Tank"));
        auto* brain = static_cast<BotController*>(get_node("WingmanInput"));
        if (!tank || !brain) return {};
        const Drive d = brain->drive(*tank, get_tree()->get_physics_delta());
        return {d.turn, d.drive, brain->wants_fire(*tank)};
    }

    void apply(const TownInputs& inputs) {
        if (auto* p1 = get_node("You/Commands")) static_cast<CommandController*>(p1)->set_input(inputs[0]);
        if (auto* p2 = get_node("Wingman/Commands")) static_cast<CommandController*>(p2)->set_input(inputs[1]);
    }

protected:
    bool _set(std::string_view key, const Value& value) override {
        if (key == "wingman_start") return value.get(&wingman_start_);
        return Node::_set(key, value);
    }

    void _ready() override {
        SceneTree* tree = get_tree();
        const auto configs = tree->get_nodes_in_group("town_coop_config");
        const TownCoopConfig* config =
            configs.empty() ? nullptr : static_cast<TownCoopConfig*>(configs.front());
        const auto sessions = tree->get_nodes_in_group("town_session");
        const TownSession* session =
            sessions.empty() ? nullptr : static_cast<TownSession*>(sessions.front());

        const auto is_room_coop_town = [](const SceneTree& t) {
            const ServerSession* s = t.server_session;
            if (!s) return false;
            if (s->get_mode() == ServerSession::Mode::Hosting && s->get_members().size() >= 2) {
                return true;
            }
            if (s->get_mode() == ServerSession::Mode::Joined &&
                s->get_active_room_scene() == "res://scenes/townsweep.scene") {
                return true;
            }
            return false;
        };

        int slots = 1;
        bool use_commands = false;
        bool ai_wingman = false;
        if (config) {
            slots = config->slots;
            use_commands = true;
            ai_wingman = config->ai_wingman && slots == 2;
        } else if (session) {
            slots = session->has_wingman() ? 2 : 1;
            use_commands = true;
            ai_wingman = slots == 2;
        } else if (is_room_coop_town(*tree)) {
            slots = 2;
            use_commands = true;
            ai_wingman = false;
        }

        for (int slot = 0; slot < slots; ++slot) {
            SceneError error;
            auto player = tree->instantiate("res://scenes/units/player_tank.scene", &error);
            if (!player || !player->get_node("Tank")) {
                std::fprintf(stderr, "TownPlayers needs a player tank: %s\n", error.to_string().c_str());
                tree->quit();
                return;
            }
            if (use_commands) player->add_child<CommandController>()->set_name("Commands");
            else player->add_child(tree->registry->create("HumanController"))->set_name("Controller");
            if (slot == 1) {
                player->set_name("Wingman");
                player->set("position", Value::of(wingman_start_));
                player->add_child<PlayerHealth>()->set_name("Health");
                Node* tank = player->get_node("Tank");
                tank->add_to_group("wingman");
                Value tint;
                tint.type = Value::Type::Color;
                tint.color = {112, 216, 255};
                tank->set("base_tint", tint);
            }
            add_child(std::move(player));
        }
        if (slots == 2) {
            if (ai_wingman) {
                auto* brain = add_child<BotController>(false);
                brain->set_name("WingmanInput");
                brain->possessed(*as_controlled_vehicle(get_node("Wingman/Tank")));
            }
            get_parent()->add_child<PowerupStatus>(true);
        }
    }

private:
    Vec2 wingman_start_{};
};

TownPlayers* find_crew(SceneTree& tree) {
    const auto crews = tree.get_nodes_in_group("town_crew");
    return crews.empty() ? nullptr : static_cast<TownPlayers*>(crews.front());
}

}  // namespace

size_t town_index(SceneTree& tree) {
    return static_cast<TownTour*>(tree.get_current_scene())->index();
}

bool enter_replica_town(SceneTree& tree, size_t index) {
    return static_cast<TownTour*>(tree.get_current_scene())->enter_replica(index);
}

void apply_town_commands(SceneTree& tree, PlayerInput local, PlayerInput remote) {
    if (auto* crew = find_crew(tree)) crew->apply({local, remote});
}

PlayerInput collect_town_slot_input(SceneTree& tree, int slot) {
    const TownPlayers* crew = find_crew(tree);
    return crew ? crew->collect_slot(slot) : PlayerInput{};
}

// A town roster is small, reliable and sent only on change. Static item
// names are unique within a layout, shared by both copies of the arena.
void save_town_status(SceneTree& server, StateBuffer& out) {
    const auto* match = find_match(&server);
    out.put(static_cast<uint32_t>(town_index(server)));
    out.put(match->phase);
    out.put(match->auto_reload);
    out.put_string(match->banner());
    out.put(find_score(&server)->score);
    out.put(find_lives(&server)->lives);
    auto* arena = server.get_nodes_in_group("vehicle_world").front();
    out.put(static_cast<Waves*>(arena->get_node("Waves"))->wave);
    const auto items = server.get_nodes_in_group("town_items");
    out.put(static_cast<uint32_t>(items.size()));
    for (const Node* item : items) out.put_string(item->get_name());
}

bool apply_town_status(SceneTree& client, StateBuffer& in, bool silent_items) {
    uint32_t index = 0;
    in.get(index);
    if (town_index(client) != index && !enter_replica_town(client, index)) return false;
    Match* match = find_match(&client);
    Match::Phase phase{};
    in.get(phase);
    if (phase == Match::Phase::Won) match->win();
    if (phase == Match::Phase::Lost) match->lose();
    in.get(match->auto_reload);
    std::string banner;
    in.get_string(banner);
    match->announce(banner, -1);
    in.get(find_score(&client)->score);
    in.get(find_lives(&client)->lives);
    Node* arena = client.get_nodes_in_group("vehicle_world").front();
    in.get(static_cast<Waves*>(arena->get_node("Waves"))->wave);
    uint32_t count = 0;
    in.get(count);
    std::vector<std::string> remaining(count);
    for (auto& name : remaining) in.get_string(name);
    for (Node* item : client.get_nodes_in_group("town_items")) {
        // The item and score are shared. A selective vehicle restore cannot
        // undo a speculative collection by a different player.
        if (std::find(remaining.begin(), remaining.end(), item->get_name()) == remaining.end()) {
            item->get_parent()->remove_child(item);
            if (!silent_items) client.audio().play("res://assets/sfx/item-get.wav", 0.55f);
        } else {
            item->add_to_group("server_confirmed");
        }
    }
    return in.ok();
}

const std::vector<TownResult>& town_results(const SceneTree& tree) {
    static const std::vector<TownResult> kEmpty;
    const Node* scene = tree.get_current_scene();
    return scene ? static_cast<const TownTour*>(scene)->results() : kEmpty;
}

void record_town_result(SceneTree& tree, TownResult result) {
    if (Node* scene = tree.get_current_scene()) {
        static_cast<TownTour*>(scene)->add_result(std::move(result));
    }
}

void clear_town_results(SceneTree& tree) {
    if (Node* scene = tree.get_current_scene()) {
        static_cast<TownTour*>(scene)->clear_results();
    }
}

void TownSession::_ready() {
    get_tree()->tick_driver = this;
    if (predict_ || replication_) get_tree()->get_root()->add_child<CosmeticLayer>();
}

// The session comes before the scene under the root, so vehicles are placed
// before they pick their sprites. A frame can come between a scene change
// and the tick that restarts replication.
void TownSession::_process(double delta) {
    place_vehicles();
    if (get_tree()->paused) return;
    for (Node* node : get_tree()->get_nodes_in_group("vehicles")) as_controlled_vehicle(node)->smoother.decay(delta);
}

void TownSession::place_vehicles() {
    SceneTree& tree = *get_tree();
    if (replication_ && client_scene_ != tree.get_current_scene()) return;
    std::optional<double> view;
    if (render_interpolation_) {
        // Tick n is on screen once n + 1 is known, so motion between them is
        // real. It waits rather than going back while the world is paused.
        const uint64_t complete = replication_ ? local_tick_ : tree.get_physics_tick();
        render_tick_ = std::max(render_tick_, static_cast<double>(complete) - 1 + tree.get_physics_interpolation_fraction());
        view = render_tick_;
    }
    if (replication_) {
        replication_->present(tree, local_tick_, view);
    } else if (view && predict_) {
        for (Node* node : tree.get_nodes_in_group("vehicles")) {
            ControlledVehicle* body = as_controlled_vehicle(node);
            body->view_pose = body->tick_poses.sample(*view);
        }
    }
}

void TownSession::_exit_tree() { get_tree()->tick_driver = nullptr; }

PlayerInput TownSession::collect_local() {
    const TownPlayers* crew = find_crew(*get_tree());
    return crew ? crew->collect_local() : PlayerInput{};
}

PlayerInput TownSession::collect_remote() {
    const TownPlayers* crew = find_crew(replication_ ? replication_->server() : *get_tree());
    return crew ? crew->collect_remote() : PlayerInput{};
}

unsigned TownSession::agreed_steps() {
    if (schedule_ == AgreedStep::Fixed) return pending_.size() > (replication_ ? replication_->delay() : 4) ? 1 : 0;
    if (schedule_ == AgreedStep::Jitter) {
        constexpr unsigned pattern[] = {0, 0, 3, 1, 0, 2};
        const unsigned steps = pattern[phase_];
        phase_ = (phase_ + 1) % 6;
        return steps;
    }
    return 1;
}

void TownSession::restore(SceneTree& tree) {
    if (!has_checkpoint_) return;
    has_checkpoint_ = false;
    // A scene change (restart) replaced the predicted nodes; nothing to undo.
    if (tree.get_current_scene() != checkpoint_scene_) return;
    if (!tree.load_state(checkpoint_)) {
        if (restore_failures_++ == 0) std::fprintf(stderr, "rollback: the tree changed since the checkpoint\n");
    }
}

// Tells each vehicle's drawing where the rebuilt timeline has it now, and
// whether that timeline is complete.
void TownSession::reach_tick(SceneTree& tree, bool finished) {
    if (!predict_) return;
    const uint64_t tick = tree.get_physics_tick();
    for (Node* node : tree.get_nodes_in_group("vehicles")) {
        ControlledVehicle* body = as_controlled_vehicle(node);
        apply_smoothing(*body, smoothing_);
        if (!body->visible) body->smoother.snap();
        if (finished) body->finish_timeline(tick);
        else body->reach_tick(tick);
    }
}

void TownSession::advance_input_tick(SceneTree& tree) {
    if (replication_) {
        if (client_scene_ != tree.get_current_scene()) {
            client_scene_ = tree.get_current_scene();
            pending_.clear();
            local_tick_ = agreed_tick_ = phase_ = 0;
            render_tick_ = 0;
            if (!replication_->start(tree, wingman_)) {
                tree.quit();
                return;
            }
        }
        replication_->advance(tree, *this);
        return;
    }
    // Read P1 against what P1 sees, then go back to the agreed world.
    const PlayerInput local = collect_local();
    restore(tree);
    reach_tick(tree, false);
    const PlayerInput remote = collect_remote();
    pending_.push_back({local, remote});
    tree.present_tick = local_tick_++;

    // A tick shown for the first time when agreed is Live; if it was shown
    // while predicted, only certain outcomes remain to be shown.
    auto first_showing = [this](uint64_t tick) {
        const bool first = !presented_any_ || tick > presented_through_;
        if (first) presented_through_ = tick;
        presented_any_ = true;
        return first;
    };

    TownPlayers* crew = find_crew(tree);
    for (unsigned steps = agreed_steps(); steps > 0 && !pending_.empty() && !tree.has_trace_error(); --steps) {
        const bool first = first_showing(tree.get_physics_tick());
        tree.tick_role = !predict_ || first ? TickRole::Live : TickRole::Agreed;
        last_agreed_ = pending_.front();
        pending_.pop_front();
        if (crew) crew->apply(last_agreed_);
        tree.step_physics();
        reach_tick(tree, false);
        ++agreed_tick_;
        crew = find_crew(tree);  // a restart may have replaced it
    }
    tree.tick_role = TickRole::Live;

    const Match* match = find_match(&tree);
    if (!predict_ || pending_.empty() || !crew || !match || !match->is_playing() || tree.has_trace_error()) {
        reach_tick(tree, true);
        return;
    }
    if (auto* cosmetics = static_cast<CosmeticLayer*>(tree.cosmetic_root)) {
        cosmetics->forget_before(tree.get_physics_tick());
    }
    checkpoint_.clear();
    tree.save_state(checkpoint_);
    checkpoint_scene_ = tree.get_current_scene();
    has_checkpoint_ = true;
    for (const TownInputs& queued : pending_) {
        tree.tick_role = first_showing(tree.get_physics_tick()) ? TickRole::Present : TickRole::Repredicted;
        crew->apply(guess_inputs(queued));
        tree.step_predicted();
        reach_tick(tree, false);
    }
    tree.tick_role = TickRole::Live;
    reach_tick(tree, true);
}

void register_town_sweep_types(NodeRegistry& registry) {
    registry.add<TownPlayers>("TownPlayers");
    registry.add<BotController>("BotController");
    registry.add<Streets>("Streets");
    registry.add<TownLayout>("TownLayout");
    registry.add<TownTour>("TownTour");
    registry.add<TownStop>("TownStop");
    registry.add<Waves>("Waves");
    registry.add<Wave>("Wave");
    registry.add<Spawn>("Spawn");
    registry.add<Powerup>("Powerup");
    registry.add<PowerupStatus>("PowerupStatus");
}

}  // namespace pocket

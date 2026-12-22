#pragma once

#include <optional>
#include <string>
#include <vector>

#include "engine/camera_2d.h"
#include "engine/physics/character_body_2d.h"
#include "features/navigation.h"
#include "features/rollback_body.h"
#include "features/tick_poses.h"

namespace pocket {

class Node;
class NodeRegistry;

// Stats for one kind of vehicle weapon. In scene files, `reload` sets
// `shot_interval` (seconds between shots). When `projectile_count > 1`,
// shells fan evenly across `spread_degrees` around the aim heading.
struct Weapon {
    std::string id = "cannon";
    real_t muzzle = 30;
    real_t shell_speed = 520;
    double shell_life = 0.6;
    int shell_damage = 1;
    bool bright_shells = false;
    double shot_interval = 1.0;
    int projectile_count = 1;
    real_t spread_degrees = 0;
};

// A mounted weapon on a vehicle: its base weapon, any temporary alternate
// weapon, active shot cooldown, and any timed fire-rate boost.
struct WeaponMount {
    Weapon weapon;
    Weapon temporary_weapon;
    bool temporary_weapon_active = false;
    double temporary_weapon_remaining = 0;
    double cooldown = 0;
    double fire_rate_interval_multiplier = 1.0;
    double fire_rate_remaining = 0;

    const Weapon& get_active_weapon() const { return temporary_weapon_active ? temporary_weapon : weapon; }
    bool has_temporary_weapon() const { return temporary_weapon_active && temporary_weapon_remaining > 0; }
    bool has_fire_rate_boost() const { return fire_rate_remaining > 0; }
    double get_shot_interval() const;
    bool apply_fire_rate_boost(double interval_multiplier, double duration);
    void clear_boosts();
    bool equip_temporary_weapon(const Weapon& next, double duration);
    void clear_temporary_weapon();
    void tick(double delta);
};

// Rollback state of a mount; the base weapon is fixed.
void save_mount(const WeaponMount& mount, StateBuffer& out);
void load_mount(WeaponMount& mount, StateBuffer& in);

// One player's held controls, independent of the device or AI that chose them.
struct PlayerInput {
    real_t turn = 0;
    real_t drive = 0;
    bool fire = false;
};

class Controller;

// Vehicle state and weapon controls exposed to controllers and game rules.
// The combat kit applies commands and owns movement, damage, and firing.
class ControlledVehicle : public CharacterBody2D, public RollbackBody {
public:
    using CharacterBody2D::CharacterBody2D;

    real_t heading = 0;
    real_t turret_heading = 0;

    // A replica can execute a received order without running tactical AI.
    Controller* prediction_controller = nullptr;
    PlayerInput last_input{};
    std::string unit_scene;

    // Drawing only: shown instead of the simulated pose when set.
    std::optional<VisualPose> view_pose;
    TickPoses tick_poses;
    // The last step or update applied was a respawn, not movement.
    bool respawned = false;
    // A session tells the drawing where its timeline has the vehicle once
    // `tick` ticks are complete, in order, and when that timeline ends.
    void reach_tick(uint64_t tick) {
        smoother.reach(tick, get_pose());
        tick_poses.reach(tick, get_pose(), respawned);
        respawned = false;
    }
    void finish_timeline(uint64_t tick) {
        smoother.finish(tick, get_pose());
        tick_poses.finish();
    }
    Node& get_rollback_node() override { return *this; }
    VisualPose get_pose() const override { return {position, heading, turret_heading}; }
    VisualPose get_drawn_pose() const {
        const VisualPose base = view_pose.value_or(get_pose());
        const VisualPose& offset = smoother.get_offset();
        return {base.position + offset.position, base.heading + offset.heading,
                base.turret_heading + offset.turret_heading};
    }
    Transform2D get_draw_transform() const override {
        return Transform2D::from(get_drawn_pose().position, rotation, scale);
    }
    // Called after a correction has cleared transient contacts. The local
    // image includes gameplay fields that don't appear in the update.
    void save_prediction(StateBuffer& out) const { _save_state(out); }
    void restore_prediction(StateBuffer& in) { _load_state(in); }
    // The same, with the state of the prediction controller.
    void save_state(StateBuffer& out) const override;
    void load_state(StateBuffer& in) override;
    virtual void save_update(StateBuffer& out) const = 0;
    virtual void apply_update(StateBuffer& in) = 0;
    // Shows a hit known only from received health: it happened after server
    // tick `after` and by `through`. Skipped if a prediction already showed it.
    virtual void show_received_hit(uint64_t after, uint64_t through) = 0;
    virtual const Node2D* nearest_opponent() const = 0;
    virtual real_t shown(real_t heading) const = 0;
    virtual int get_team() const = 0;
    virtual int get_owner_id() const = 0;

    virtual int get_health() const = 0;
    virtual int get_max_health() const = 0;
    virtual int heal(int amount) = 0;

    virtual const Weapon& get_weapon() const = 0;
    virtual const Weapon& get_base_weapon() const = 0;
    virtual double get_weapon_cooldown() const = 0;
    virtual double get_shot_interval() const = 0;
    virtual bool has_fire_rate_boost() const = 0;
    virtual double get_fire_rate_boost_remaining() const = 0;
    virtual bool apply_fire_rate_boost(double interval_multiplier, double duration) = 0;
    virtual void clear_weapon_boosts() = 0;
    virtual bool has_temporary_weapon() const = 0;
    virtual double get_temporary_weapon_remaining() const = 0;
    virtual bool equip_temporary_weapon(const Weapon& weapon, double duration) = 0;
    virtual void clear_temporary_weapon() = 0;
};

struct Drive {
    // Fractions of the vehicle's maximum turn rate and drive speed.
    real_t turn = 0;
    real_t drive = 0;
};

class Controller : public Node {
public:
    explicit Controller(std::string name) : Node(std::move(name)) { add_to_group("controllers"); }

    void save_prediction(StateBuffer& out) const { _save_state(out); }
    void restore_prediction(StateBuffer& in) { _load_state(in); }

    virtual void possessed(const ControlledVehicle&) {}
    virtual void respawned(const ControlledVehicle&) {}
    // Drive runs before movement. Aim and fire are evaluated after movement.
    virtual Drive drive(const ControlledVehicle& vehicle, double delta) = 0;
    virtual real_t aim_heading(const ControlledVehicle& vehicle) { return vehicle.turret_heading; }
    virtual bool wants_fire(const ControlledVehicle&) { return false; }
};

PlayerInput read_player_input(const SceneTree& tree, const ControlledVehicle& vehicle);

class CommandController : public Controller {
public:
    CommandController() : Controller("CommandController") {}
    void set_input(PlayerInput input) { input_ = input; }
    Drive drive(const ControlledVehicle&, double) override { return {input_.turn, input_.drive}; }
    bool wants_fire(const ControlledVehicle&) override { return input_.fire; }

protected:
    void _save_state(StateBuffer& out) const override { out.put(input_); }
    void _load_state(StateBuffer& in) override { in.get(input_); }

private:
    PlayerInput input_;
};

// Executes route/move orders and engages nearby opponents across ticks.
// Properties: fire_range; fixed_gun (default false) for a vehicle whose gun
// points where it does. It turns to fight an opponent it has a clear shot
// at. Out of everyone's sight it points at a place where one is about to
// come out, and waits. The rest of the time it follows its order.
class BotVehicleController : public Controller {
public:
    using Controller::Controller;

    void possessed(const ControlledVehicle& vehicle) override;
    void respawned(const ControlledVehicle& vehicle) override;
    Drive drive(const ControlledVehicle& vehicle, double delta) final;
    real_t aim_heading(const ControlledVehicle& vehicle) final;
    bool wants_fire(const ControlledVehicle& vehicle) final;

    bool set_move_destination(const ControlledVehicle& vehicle, Vec2 destination,
                              NavNodeId start_override = kInvalidNavNode);
    void clear_move_order();
    // A client follows this order until it arrives or receives a replacement.
    void follow_received_order(const ControlledVehicle& vehicle, bool valid, Vec2 goal);
    void track_received_target(const Node2D* target) { received_target_ = target; }
    MoveStatus get_move_status() const { return follower_.get_status(); }
    const NavPath& get_active_path() const { return follower_.get_path(); }
    NavNodeId get_goal_node() const { return goal_node_; }
    void add_edge_penalty(NavNodeId from, NavNodeId to, real_t extra_cost, double duration);

protected:
    struct MoveOrder {
        Vec2 destination{};
        bool valid = false;
        double reconsider_after = 0;
        bool exact = false;     // go on from the last corner to the destination
        bool may_stop = true;   // a fixed gun may leave the way to aim
        bool may_wait = true;   // and to wait for an opponent to come out
    };

    // Whether a shot fired from `from` would hit the opponent; `aim` is
    // where to point, ahead of one that moves.
    bool find_shot(const ControlledVehicle& vehicle, Vec2 from, const ControlledVehicle& opponent, Vec2* aim) const;

    // How many opponents have a clear line to `at`.
    int count_lines_to(const ControlledVehicle& vehicle, Vec2 at) const;

    virtual MoveOrder choose_move_order(const ControlledVehicle& vehicle, MoveStatus last_status) = 0;
    bool _set(std::string_view key, const Value& value) override;
    void _save_state(StateBuffer& out) const override;
    void _load_state(StateBuffer& in) override;

private:
    struct TimedEdgePenalty {
        NavEdgePenalty penalty;
        double remaining = 0;
    };

    enum class TeammateAhead { None, Yield, HeadOnReplan };
    TeammateAhead check_teammate_ahead(const ControlledVehicle& vehicle) const;
    // The nearest opponent there is a shot at from here.
    bool find_target(const ControlledVehicle& vehicle, Vec2* aim) const;
    // The heading to turn to, or keep, to meet an opponent that comes into
    // sight soon. None while one can already shoot at the vehicle.
    bool find_ambush(const ControlledVehicle& vehicle, real_t* heading) const;

    bool has_received_order_ = false;
    MoveOrder received_order_;
    const Node2D* received_target_ = nullptr;
    PathFollower follower_;
    NavNodeId goal_node_ = kInvalidNavNode;
    double reconsider_time_ = 0;
    double head_on_cooldown_ = 0;
    bool has_reconsider_timer_ = false;
    std::vector<TimedEdgePenalty> penalties_;
    real_t fire_range_ = 260;
    bool fixed_gun_ = false;
    bool may_stop_ = true;
    bool may_wait_ = true;
    bool aiming_ = false;  // off its way, to shoot
};

// Where a session that predicts puts cosmetic nodes: shots, sparks and
// explosions on the local clock. It is SceneTree::cosmetic_root, drawn
// over the world and under the HUD. While it exists, real shells aren't
// drawn; each shot shown is a cosmetic shell, and an agreed shot that was
// never shown gets one where it would be by now. It also remembers which
// hits were shown, so one that no present tick saw is shown when agreed.
class CosmeticLayer : public CanvasLayer {
public:
    CosmeticLayer();

    // A cosmetic shell already `ahead` seconds into its flight.
    void add_shot(Vec2 at, Vec2 velocity, double life, int team, bool bright, double ahead);
    void add_burst(Vec2 at, real_t size);
    void record_shot(const void* shooter, uint64_t tick) { shown_.push_back({shooter, tick}); }
    bool was_shown(const void* shooter, uint64_t tick) const;
    void record_hit(const void* target, uint64_t tick) { shown_hits_.push_back({target, tick}); }
    // Whether a hit on `target` was shown from tick `first` to `last`, or
    // near enough that a correction could have moved it.
    bool was_hit_shown(const void* target, uint64_t first, uint64_t last) const;
    void forget_before(uint64_t tick);

    int presented_shots = 0;  // shown at the present tick
    int late_shots = 0;       // shown only when agreed

protected:
    void _ready() override;
    void _exit_tree() override;
    void _process(double delta) override;

private:
    struct Shown {
        const void* vehicle;
        uint64_t tick;
    };
    std::vector<Shown> shown_;
    std::vector<Shown> shown_hits_;
};

void register_vehicle_combat_types(NodeRegistry& registry);
int combat_player_id(const Node& node);  // 0 for a node other than Player
ControlledVehicle* as_controlled_vehicle(Node* node);
const ControlledVehicle* as_controlled_vehicle(const Node* node);

}  // namespace pocket

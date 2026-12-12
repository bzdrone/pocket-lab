#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "engine/math.h"
#include "engine/node.h"
#include "engine/node2d.h"
#include "engine/physics/character_body_2d.h"
#include "features/leaderboard.h"
#include "game/common.h"

namespace pocket {

class Input;
class Sprite2D;

enum class TerrainMaterial : uint8_t {
    Tarmac = 0,
    Gravel = 1,
    Mud = 2,
    Ice = 3,
    Verge = 4,
    HardBank = 5
};

enum class TyreKind : uint8_t { Street = 0, Gravel = 1, Mud = 2, Spiked = 3 };

struct SurfaceHandling {
    real_t max_speed = 0;
    real_t accel = 0;
    real_t brake_decel = 0;
    real_t reverse_max = 0;
    real_t lateral_grip = 0;
    real_t handbrake_lateral_grip = 0;
    real_t steer_rate = 0;
    real_t yaw_damping = 0;
    real_t verge_drag = 0;
    real_t coast_drag = 0;
    int grip_rating = 0;  // 0..5
};

const SurfaceHandling& get_surface_handling(TerrainMaterial material, TyreKind tyre);
const char* get_tyre_name(TyreKind tyre);
const char* get_material_name(TerrainMaterial material);
TyreKind get_recommended_tyre(TerrainMaterial material);

struct RoutePose {
    Vec2 position{};
    Vec2 tangent{1, 0};
    Vec2 normal{0, 1};
    real_t heading = 0;
    real_t distance = 0;
};

struct CourseSample {
    real_t distance = 0;
    real_t signed_offset = 0;
    Vec2 tangent{1, 0};
    Vec2 normal{0, 1};
    TerrainMaterial material = TerrainMaterial::Tarmac;
    bool on_road = false;
    bool in_verge = false;
    bool past_bank = false;
    bool on_lake = false;
};

// Multi-surface rally course across 2 rounds (Round 1: 1 Tarmac, 2 Gravel,
// 3 Mud, 4 Ice; Round 2: 5..8 longer hairpin and S-section stages) with
// optional localized road material patches. Joins group "rally_course".
class RallyCourse : public Node2D {
public:
    static constexpr int kStageCount = 8;

    RallyCourse();

    void set_stage(int stage_number);
    void next_stage();
    void add_surface_patch(real_t start_dist, real_t end_dist, TerrainMaterial material);
    void clear_surface_patches();

    CourseSample sample_point(Vec2 p) const;
    RoutePose sample_distance(real_t d) const;

    int get_stage() const { return stage_; }
    TerrainMaterial get_base_material() const { return base_material_; }
    real_t get_par_time() const { return par_time_; }
    const char* get_stage_title() const { return get_stage_title(stage_); }
    static const char* get_stage_title(int stage);

    real_t get_length() const { return total_length_; }
    real_t get_road_half_width() const { return road_half_width_; }
    real_t get_verge_width() const { return verge_width_; }
    real_t get_start_distance() const { return start_distance_; }
    real_t get_checkpoint_distance() const { return checkpoint_distance_; }
    real_t get_finish_distance() const { return finish_distance_; }
    Vec2 get_world_min() const { return world_min_; }
    Vec2 get_world_max() const { return world_max_; }
    const std::vector<RoutePose>& get_samples() const { return samples_; }

protected:
    void _draw(Canvas& canvas) override;
    bool _set(std::string_view key, const Value& value) override;

private:
    struct SceneryProp {
        Vec2 pos{};
        Vec2 size{};
        real_t radius = 10;
        uint8_t kind = 0;  // 0=pine/tree, 1=rock, 2=chevron, 3=village building
        Color color{};
        Color accent{};
    };

    struct GroundPatch {
        Vec2 pos{};
        real_t rx = 40;
        real_t ry = 25;
        real_t angle = 0;
    };

    struct SurfacePatch {
        real_t start_dist = 0;
        real_t end_dist = 0;
        TerrainMaterial material = TerrainMaterial::Ice;
    };

    void rebuild_course();
    void build_scenery();
    bool is_point_on_lake(Vec2 p) const;
    TerrainMaterial material_at_distance(real_t d) const;

    int stage_ = 1;
    TerrainMaterial base_material_ = TerrainMaterial::Tarmac;
    real_t par_time_ = 18.0f;
    real_t road_half_width_ = 52;
    real_t verge_width_ = 36;
    real_t start_distance_ = 260;
    real_t checkpoint_distance_ = 0;
    real_t finish_distance_ = 0;
    real_t total_length_ = 0;

    bool has_lake_ = false;
    Vec2 world_min_{0, 0};
    Vec2 world_max_{3440, 1040};
    Vec2 lake_center_{2720, 620};
    Vec2 lake_radii_{490, 235};

    std::vector<RoutePose> samples_;
    std::vector<GroundPatch> ground_patches_;
    std::vector<SceneryProp> props_;
    std::vector<SurfacePatch> surface_patches_;
};

// World-space tyre tracks and surface spray particles drawn above the road
// and beneath the rally car. Joins group "rally_effects".
class RallyEffects : public Node2D {
public:
    RallyEffects();

    void add_track(Vec2 from, Vec2 to, Color color, real_t width);
    void spawn_spray(Vec2 pos, Vec2 vel, Color color, real_t radius, real_t life);
    void clear();

protected:
    void _physics_process(double delta) override;
    void _draw(Canvas& canvas) override;

private:
    static constexpr int kMaxTracks = 320;
    static constexpr int kMaxParticles = 96;

    struct TrackSegment {
        Vec2 from{};
        Vec2 to{};
        Color color{};
        real_t width = 2;
        bool active = false;
    };

    struct SprayParticle {
        Vec2 pos{};
        Vec2 vel{};
        Color color{};
        real_t radius = 2;
        real_t age = 0;
        real_t life = 0;
        bool active = false;
    };

    TrackSegment tracks_[kMaxTracks]{};
    int track_head_ = 0;
    SprayParticle particles_[kMaxParticles]{};
    int particle_head_ = 0;
};

// Player-controlled top-down rally car with material- and tyre-dependent grip,
// drift, verge drag, tyre tracks, and camera lead/shake.
// Joins groups "players" and "rally_car".
class RallyCar : public CharacterBody2D {
public:
    RallyCar();

    void set_tyre(TyreKind kind);
    void set_engine_upgraded(bool upgraded) { engine_upgraded_ = upgraded; }
    bool has_engine_upgrade() const { return engine_upgraded_; }
    void cycle_tyre();
    void reset_to_start();

    TyreKind get_tyre() const { return tyre_; }
    TerrainMaterial get_current_material() const { return current_material_; }
    real_t get_heading() const { return heading_; }
    real_t get_speed() const { return velocity.length(); }
    real_t get_slip_ratio() const { return slip_ratio_; }
    real_t get_progress() const;
    real_t get_course_distance() const { return course_distance_; }
    bool is_braking() const { return braking_; }
    bool is_handbraking() const { return handbraking_; }
    bool is_off_road() const { return off_road_; }

protected:
    void _ready() override;
    void _physics_process(double delta) override;
    bool _set(std::string_view key, const Value& value) override;

private:
    void sync_sprite();
    void update_camera(double delta, bool snap);
    Vec2 compute_shake_offset() const;

    bool engine_upgraded_ = false;
    TyreKind tyre_ = TyreKind::Street;
    TerrainMaterial current_material_ = TerrainMaterial::Tarmac;
    real_t start_distance_ = 260;
    real_t heading_ = 0;
    real_t angular_velocity_ = 0;
    real_t slip_ratio_ = 0;
    real_t course_distance_ = 0;
    real_t max_distance_ = 0;
    bool braking_ = false;
    bool handbraking_ = false;
    bool off_road_ = false;
    real_t shake_trauma_ = 0;
    uint32_t rng_ = 0x13572468u;
    Vec2 prev_rear_left_{};
    Vec2 prev_rear_right_{};
    bool has_prev_wheels_ = false;
    double effect_accum_ = 0;

    Sprite2D* sprite_ = nullptr;
};

// Owns stage timing, the campaign economy, and completion eligibility.
// An opt-in practice scene can skip stages and change tyres without scoring.
class RallyStage : public HudStatus {
public:
    RallyStage();

    enum class Phase { Racing, ServicePark, TimeUp, Results, PracticeClear };
    static constexpr size_t kLeaderboardSize = 10;

    void reset_stage();

    Phase get_phase() const { return phase_; }
    bool is_practice() const { return practice_; }
    int64_t get_bank() const { return bank_; }  // deciseconds
    int get_shop_selection() const { return shop_selection_; }
    bool owns_tyre(TyreKind kind) const { return (owned_tyres_ & (1u << static_cast<unsigned>(kind))) != 0; }
    bool owns_engine_upgrade() const { return owns_engine_upgrade_; }
    const Placement& get_placement() const { return placement_; }
    const std::vector<LeaderboardRow>& get_leaderboard_rows() const { return leaderboard_.get_rows(); }

    real_t get_time_limit() const { return time_limit_; }
    real_t get_time_remaining() const { return time_remaining_; }
    real_t get_time_to_spare() const { return time_to_spare_; }
    real_t get_progress() const;
    bool has_crossed_checkpoint() const { return crossed_checkpoint_; }

    std::string hud_text() const override;
    std::string summary_text() const override;

protected:
    void _ready() override;
    void _physics_process(double delta) override;
    bool _set(std::string_view key, const Value& value) override;

private:
    void start_run();
    void finish_stage(RallyCourse& course, Match* match);
    void process_service_park(const Input& input, bool tapped);
    void select_shop_item(int item);
    void sync_par_time();

    Phase phase_ = Phase::Racing;
    bool practice_ = false;
    int completed_stages_ = 0;
    int64_t bank_ = 0;
    unsigned owned_tyres_ = 1u;  // Street is always available.
    bool owns_engine_upgrade_ = false;
    int shop_selection_ = 0;
    LeaderboardStore leaderboard_{"time_to_spare", ScoreOrder::HigherIsBetter, kLeaderboardSize};
    Placement placement_;
    bool custom_time_limit_ = false;
    real_t time_limit_ = 18.0f;
    real_t time_remaining_ = 18.0f;
    real_t time_to_spare_ = 0.0f;
    bool crossed_checkpoint_ = false;
    double ended_time_ = 0;
    bool pointer_was_down_ = true;
};

// Screen-space HUD for Time to Spare (placed under a CanvasLayer).
class RallyHud : public Node {
public:
    RallyHud() : Node("RallyHud") {}

protected:
    void _draw(Canvas& canvas) override;
};

RallyCourse* find_rally_course(SceneTree* tree);
RallyEffects* find_rally_effects(SceneTree* tree);
RallyCar* find_rally_car(SceneTree* tree);
RallyStage* find_rally_stage(SceneTree* tree);

}  // namespace pocket

#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "engine/camera_2d.h"
#include "engine/math.h"
#include "engine/node.h"
#include "engine/node2d.h"
#include "engine/physics/character_body_2d.h"
#include "engine/state_buffer.h"
#include "features/leaderboard.h"
#include "features/rollback.h"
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
    static TerrainMaterial get_stage_material(int stage);  // the stage's main surface

    real_t get_length() const { return total_length_; }
    real_t get_road_half_width() const { return road_half_width_; }
    real_t get_verge_width() const { return verge_width_; }
    real_t get_start_distance() const { return start_distance_; }
    // Checkpoints sit about checkpoint_spacing apart, so longer stages have more.
    int get_checkpoint_count() const { return static_cast<int>(checkpoints_.size()); }
    real_t get_checkpoint_distance(int index) const { return checkpoints_[static_cast<size_t>(index)]; }
    real_t get_checkpoint_spacing() const { return checkpoint_spacing_; }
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
    void place_checkpoints();
    void build_scenery();
    bool is_point_on_lake(Vec2 p) const;
    TerrainMaterial material_at_distance(real_t d) const;

    int stage_ = 1;
    TerrainMaterial base_material_ = TerrainMaterial::Tarmac;
    real_t par_time_ = 18.0f;
    real_t road_half_width_ = 52;
    real_t verge_width_ = 36;
    real_t start_distance_ = 260;
    real_t checkpoint_spacing_ = 1500;
    std::vector<real_t> checkpoints_;
    real_t finish_distance_ = 0;
    real_t total_length_ = 0;

    bool has_lake_ = false;
    Vec2 world_min_{0, 0};
    Vec2 world_max_{3440, 1040};
    Vec2 lake_center_{2720, 620};
    Vec2 lake_radii_{490, 235};

    // The box around a run of road segments, so sample_point can skip runs
    // that are too far away to hold the nearest one.
    struct RoadBox {
        Vec2 min{};
        Vec2 max{};
    };
    static constexpr size_t kSegmentsPerBox = 16;
    void build_road_boxes();

    std::vector<RoutePose> samples_;
    std::vector<RoadBox> road_boxes_;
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
    // Ages tracks and spray by one tick, for a client that does not step the scene.
    void step(double delta) { _physics_process(delta); }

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

// One driver's controls for one physics tick. Solo play reads it from the
// local Input; a networked stage will deliver it from each slot.
struct RallyInput {
    real_t steer = 0;     // -1 left .. 1 right
    real_t throttle = 0;  // 0..1
    real_t brake = 0;     // 0..1
    bool handbrake = false;
};

// Top-down rally car with material- and tyre-dependent grip, drift, verge
// drag and tyre tracks. Each car has a driver slot; the car reads the local
// controls unless it is given commands. Joins groups "players" and
// "rally_car".
class RallyCar : public CharacterBody2D, public RollbackBody {
public:
    static constexpr int kMaxSlots = 8;

    RallyCar();

    int get_slot() const { return slot_; }
    void set_slot(int slot) { slot_ = slot; }
    // Drive from commands instead of the local controls, one per tick.
    void set_command(const RallyInput& command);
    bool reads_local_input() const { return local_input_; }
    // Where reset_to_start places the car: a course distance and an offset
    // across the road, for grid positions.
    void set_start(real_t distance, real_t lateral);
    real_t get_start_distance() const { return start_distance_; }
    // Contact with other cars that have it. Cars without contact pass
    // through every car; a solo car keeps the scene's layers.
    void set_contact(bool contact);
    bool has_contact() const { return contact_; }
    const RallyInput& get_command() const { return command_; }
    Node& get_rollback_node() override { return *this; }
    VisualPose get_pose() const override { return {position, heading_, 0}; }
    // Drawn with what is left of a networked correction still fading out.
    Transform2D get_draw_transform() const override {
        const VisualPose& offset = smoother.get_offset();
        return Transform2D::from(position + offset.position, rotation + offset.heading, scale);
    }
    // The car's simulation state, for snapshots and rewinds. The command it
    // is driven by travels separately.
    void write_state(StateBuffer& out) const;
    bool read_state(StateBuffer& in);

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
    real_t get_shake_trauma() const { return shake_trauma_; }

protected:
    void _ready() override;
    void _physics_process(double delta) override;
    // tyre, start_distance, slot, local_input.
    bool _set(std::string_view key, const Value& value) override;

private:
    void sync_sprite();

    int slot_ = 0;
    bool local_input_ = true;
    bool contact_ = false;
    real_t start_lateral_ = 0;
    RallyInput command_;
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

// Follows one driver's car with a speed lead and impact shake, inside the
// course's world bounds. Set slot to the local driver. Joins group
// "rally_camera".
class RallyCamera : public Camera2D {
public:
    RallyCamera() {
        set_name("RallyCamera");
        add_to_group("rally_camera");
    }

    int get_slot() const { return slot_; }
    void set_slot(int slot) { slot_ = slot; }
    // Jump to the followed car and take the course's limits.
    void snap();
    // One tick of following, for a client that does not step the scene.
    void step_follow(double delta) { follow(delta, false); }

protected:
    void _ready() override;
    void _physics_process(double delta) override;
    // slot.
    bool _set(std::string_view key, const Value& value) override;

private:
    void follow(double delta, bool snap);

    int slot_ = 0;
};

// One driver's run: the stage clock and checkpoints, the bank, owned gear,
// cleared stages and retries. The stage holds one per car slot.
struct RallyDriver {
    real_t time_remaining = 18.0f;
    real_t time_to_spare = 0.0f;
    int checkpoints_crossed = 0;
    bool on_stage = true;  // false once this driver has finished or run out of time
    int completed_stages = 0;
    int64_t bank = 0;               // deciseconds
    unsigned owned_tyres = 1u;      // Street is always available.
    bool owns_engine_upgrade = false;
    int retries_left = 3;
    bool dnf = false;
    // Networked stages: a driver with a car on the course, and whether this
    // stage counts for them (late arrivals and timeouts drive unranked).
    bool present = true;
    bool ranked = true;
    bool ready = false;     // done shopping at the Service Park
    int ranked_starts = 0;  // stages started from the grid


    bool owns_tyre(TyreKind kind) const { return (owned_tyres & (1u << static_cast<unsigned>(kind))) != 0; }
};

// A run's ranked score: stages cleared, then banked deciseconds. Every finish
// (8 stages) ranks above every DNF, and a DNF further on ranks above one
// further back. This is the score of the public board's ruleset 1, the
// game's work-in-progress ruleset.
// The bank is capped at an hour, the cap agreed with the online board, so the
// highest score is 836000.
constexpr int64_t kRallyStageScoreStep = 100000;
constexpr int64_t kRallyMaxBank = 36000;
int64_t rally_score(int stages_cleared, int64_t bank);
int rally_score_stages(int64_t score);
int64_t rally_score_bank(int64_t score);
std::string format_rally_score(int64_t score);

// Owns stage timing, the campaign economy, and completion eligibility.
// A run has a few retries; TIME UP with none left ends it as a DNF, which
// still records and reports a score. An opt-in practice scene can skip
// stages and change tyres without scoring, and retries without limit.
// Each car's driver has their own clock and economy; the local driver's
// finish or time-up moves the stage on, and the getters below report the
// local driver.
class RallyStage : public HudStatus {
public:
    RallyStage();

    enum class Phase { Racing, ServicePark, TimeUp, Results, PracticeClear };
    // Solo play, the host's authoritative stage, or a driver's view of it.
    enum class NetRole { Solo, Host, Client };
    static constexpr size_t kLeaderboardSize = 10;
    static constexpr const char* kRuleset = "1";

    void reset_stage();

    // --- Networked stages ---
    // An authoritative stage for slot_count drivers with no local driver.
    // Every car waits off the course until it is placed.
    void begin_host(int slot_count);
    // A driver's view: the scene's car becomes the local slot's.
    void begin_client(int slot_count, int local_slot);
    NetRole get_net_role() const { return net_role_; }
    // The first tick that moves cars and runs clocks; 0 until scheduled.
    void set_go_tick(uint64_t tick) { go_tick_ = tick; }
    uint64_t get_go_tick() const { return go_tick_; }
    // A car that may not move this tick: before GO, or off the course.
    bool is_held(uint64_t tick, int slot) const;
    RallyDriver* edit_driver(int slot);
    // The car of a slot, created like the scene's car if needed.
    static Color slot_tint(int slot);
    RallyCar* spawn_car(int slot);
    void remove_car(int slot);
    // Takes a driver off the course.
    void park_driver(int slot);
    // A ranked start on grid position 0..3: two rows of two.
    void place_on_grid(int slot, int grid);
    bool is_grid_taken(int grid) const;
    // An unranked start on the line, without contact.
    void place_unranked(int slot);
    // A driver's tick: countdown cues from the estimated server tick, the
    // camera, effects and banners, and Service Park choices.
    void step_client(uint64_t server_tick, uint64_t present_tick, double delta);

    // --- Networked rally ---
    // Ticks every driver has to shop before the next grid.
    static constexpr uint64_t kServiceTicks = 1800;
    struct Standing {
        int slot = 0;
        int place = 0;
        int64_t bank = 0;
    };
    // Present drivers with a ranked start, by bank; equal banks share a place.
    std::vector<Standing> get_standings() const;
    uint64_t get_service_deadline() const { return service_deadline_; }
    // The host's tick as this driver last estimated it.
    uint64_t get_server_tick() const { return server_tick_seen_; }
    // The host applies a driver's purchase, refit or Ready during service.
    // Purchases are charged at once and stay fitted; Ready only ends the
    // wait sooner.
    void host_shop(int slot, int item);
    // The stage the host has just moved on to, once; 0 otherwise.
    int take_next_stage();
    // A driver joining during service waits, unranked, for the next grid.
    void place_in_service(int slot);
    // A driver's view of the host's phase and stage.
    void apply_host_phase(Phase phase, int stage_number, uint64_t service_deadline);
    // The driver's Service Park choice for the host, once; -1 otherwise.
    int take_shop_request() { return std::exchange(shop_request_, -1); }
    // The host has gone: show the standings so far until a key press.
    void show_host_left();
    bool has_host_left() const { return host_left_; }

    Phase get_phase() const { return phase_; }
    bool is_practice() const { return practice_; }
    int get_local_slot() const { return local_slot_; }
    int get_driver_count() const { return static_cast<int>(drivers_.size()); }
    // A driver by slot, or nullptr when no car has that slot.
    const RallyDriver* get_driver(int slot) const;
    const RallyDriver& local() const { return drivers_[static_cast<size_t>(local_slot_)]; }
    RallyCar* get_local_car() const;
    // Sample once for the local driver, before predicting or sending a command.
    RallyInput read_local_input();

    int64_t get_bank() const { return local().bank; }  // deciseconds
    // Service Park rows: the four tyres by TyreKind, the engine, then READY.
    static constexpr int kReadyItem = 5;
    static constexpr int kShopItems = kReadyItem + 1;
    static int64_t get_item_price(int item);  // deciseconds
    int get_shop_selection() const { return shop_selection_; }
    bool is_local_ready() const { return local().ready; }
    bool is_networked() const { return net_role_ != NetRole::Solo; }
    bool owns_tyre(TyreKind kind) const { return local().owns_tyre(kind); }
    bool owns_engine_upgrade() const { return local().owns_engine_upgrade; }
    const Placement& get_placement() const { return placement_; }
    uint64_t get_report_ticket() const { return report_ticket_; }
    int get_completed_stages() const { return local().completed_stages; }
    int get_retries_left() const { return local().retries_left; }
    bool is_dnf() const { return local().dnf; }
    int64_t get_run_score() const { return rally_score(local().completed_stages, local().bank); }
    bool reports_online() const { return report_online_ && !practice_ && !custom_time_limit_; }
    const std::vector<LeaderboardRow>& get_leaderboard_rows() const { return leaderboard_.get_rows(); }

    real_t get_time_limit() const { return time_limit_; }
    real_t get_time_remaining() const { return local().time_remaining; }
    real_t get_time_to_spare() const { return local().time_to_spare; }
    real_t get_progress() const;
    int get_checkpoints_crossed() const { return local().checkpoints_crossed; }
    real_t get_checkpoint_bonus() const { return checkpoint_bonus_; }

    std::string hud_text() const override;
    std::string summary_text() const override;

protected:
    void _ready() override;
    void _exit_tree() override;
    void _physics_process(double delta) override;
    bool _set(std::string_view key, const Value& value) override;

private:
    void size_drivers();
    void start_run();
    void finish_stage(RallyCourse& course, Match* match);
    void time_up(Match* match);
    void record_run();
    void process_service_park(const Input& input, bool tapped);
    void select_shop_item(int item);
    void choose_shop_item(int item);
    static bool apply_shop(RallyDriver& driver, RallyCar& car, int item);
    void end_networked_stage(uint64_t tick);
    void start_next_networked_stage();
    void sync_par_time();
    RallyDriver& local_driver() { return drivers_[static_cast<size_t>(local_slot_)]; }
    void step_host(double delta);

    Phase phase_ = Phase::Racing;
    bool practice_ = false;
    int local_slot_ = 0;
    std::vector<RallyDriver> drivers_{1};
    NetRole net_role_ = NetRole::Solo;
    uint64_t go_tick_ = 0;
    int countdown_cue_ = -1;
    real_t grid_start_ = 260;
    std::vector<int> grid_of_slot_;
    uint64_t service_deadline_ = 0;
    int next_stage_ = 0;
    int shop_request_ = -1;
    bool host_left_ = false;
    bool client_pointer_down_ = false;
    uint64_t server_tick_seen_ = 0;
    int shop_selection_ = 0;
    int retries_ = 3;
    LeaderboardStore leaderboard_{"time_to_spare-2", ScoreOrder::HigherIsBetter, kLeaderboardSize};
    Placement placement_;
    uint64_t report_ticket_ = 0;
    bool report_online_ = false;
    bool custom_time_limit_ = false;
    real_t time_limit_ = 18.0f;
    real_t checkpoint_bonus_ = 2.0f;
    double ended_time_ = 0;
    bool pointer_was_down_ = true;
    enum class Swipe { Idle, Driving, WaitForLift };
    Swipe swipe_ = Swipe::Idle;
    Vec2 swipe_origin_{};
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
// The first car in the tree, or the car with a given driver slot.
RallyCar* find_rally_car(SceneTree* tree);
RallyCar* find_rally_car(SceneTree* tree, int slot);
RallyStage* find_rally_stage(SceneTree* tree);

}  // namespace pocket

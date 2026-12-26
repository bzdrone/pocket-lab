// Time to Spare multi-surface rally tests: 8-stage geometry and non-overlap
// checks, 4x4 terrain-material x tyre handling matrix, localized surface
// patches, practice shortcuts, eight-stage campaign and purchases, timeout,
// completion-only submission, and two cars sharing a stage.

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>

#include "engine/camera_2d.h"
#include "engine/node2d.h"
#include "engine/online/score_reporter.h"
#include "engine/platform_headless.h"
#include "engine/save_data.h"
#include "engine/scene_file.h"
#include "engine/scene_tree.h"
#include "engine/sprite_2d.h"
#include "game/common.h"
#include "game/scenes.h"
#include "games/time_to_spare/time_to_spare.h"

using namespace pocket;

namespace {

int g_failures = 0;

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
            ++g_failures;                                                    \
        }                                                                    \
    } while (0)

NodeRegistry make_registry() {
    NodeRegistry registry;
    register_engine_types(registry);
    register_common_types(registry);
    register_time_to_spare_types(registry);
    return registry;
}

bool load_scene_text(SceneTree& tree, const NodeRegistry& registry, std::string_view text) {
    tree.registry = &registry;
    SceneError err;
    auto root = load_scene(text, registry, "test", &err);
    if (!root) {
        std::printf("scene parse error: %s\n", err.to_string().c_str());
        return false;
    }
    tree.get_root()->add_child(std::move(root));
    return true;
}

constexpr std::string_view kTestStageScene = R"(
[scene format=1]
[node name="Root" type="Level"]
gravity = Vector2(0, 0)
[node name="Match" type="Match" parent="."]
win_text = "STAGE CLEAR"
lose_text = "TIME UP"
auto_reload = false
[node name="Course" type="RallyCourse" parent="."]
stage = 1
road_half_width = 52
verge_width = 36
[node name="Effects" type="RallyEffects" parent="."]
[node name="Car" type="RallyCar" parent="."]
tyre = "street"
start_distance = 260
[node name="Camera2D" type="RallyCamera" parent="."]
limit_left = 0
limit_top = 0
limit_right = 3440
limit_bottom = 1040
[node name="Stage" type="RallyStage" parent="."]
practice = true
)";

real_t total_abs_turn(const RallyCourse& course) {
    const auto& samples = course.get_samples();
    real_t sum = 0;
    for (size_t i = 1; i < samples.size(); ++i) {
        real_t d = std::fmod(samples[i].heading - samples[i - 1].heading + 3.14159265f, 6.2831853f);
        if (d < 0) d += 6.2831853f;
        d -= 3.14159265f;
        sum += std::fabs(d);
    }
    return sum;
}

void test_all_eight_stages_and_geometry() {
    RallyCourse course;
    real_t lengths[RallyCourse::kStageCount + 1]{};
    real_t turns[RallyCourse::kStageCount + 1]{};

    for (int s = 1; s <= RallyCourse::kStageCount; ++s) {
        course.set_stage(s);
        CHECK(course.get_stage() == s);
        CHECK(course.get_length() > 3000.0f);
        // Checkpoints run in order about checkpoint_spacing apart, so the long
        // Round 2 stages have several and the Round 1 sprints have one.
        const int checkpoints = course.get_checkpoint_count();
        CHECK(s <= 4 ? checkpoints == 1 : checkpoints >= 4);
        real_t previous = course.get_start_distance();
        for (int i = 0; i < checkpoints; ++i) {
            const real_t gap = course.get_checkpoint_distance(i) - previous;
            CHECK(gap > course.get_checkpoint_spacing() * 0.75f && gap < course.get_checkpoint_spacing() * 1.4f);
            previous = course.get_checkpoint_distance(i);
        }
        CHECK(course.get_finish_distance() > previous);
        lengths[s] = course.get_length();
        turns[s] = total_abs_turn(course);

        const RoutePose start = course.sample_distance(course.get_start_distance());
        const CourseSample center = course.sample_point(start.position);
        CHECK(center.on_road);
        CHECK(!center.in_verge);
        CHECK(!center.past_bank);
        CHECK(center.material == course.get_base_material());

        const CourseSample verge = course.sample_point(start.position + start.normal * 68.0f);
        CHECK(!verge.on_road);
        CHECK(verge.in_verge);
        CHECK(!verge.past_bank);

        const CourseSample bank = course.sample_point(start.position + start.normal * 120.0f);
        CHECK(bank.past_bank);

        // Non-overlap invariant across distant legs of each course.
        const auto& samples = course.get_samples();
        real_t min_sep = 1e9f;
        for (size_t i = 0; i < samples.size(); ++i) {
            for (size_t j = i + 1; j < samples.size(); ++j) {
                if (samples[j].distance - samples[i].distance <= 420.0f) continue;
                const real_t d = (samples[j].position - samples[i].position).length();
                if (d < min_sep) min_sep = d;
            }
        }
        if (min_sep < 220.0f) {
            std::printf("stage %d min distant separation %.1f px\n", s, static_cast<double>(min_sep));
        }
        CHECK(min_sep >= 220.0f);
    }

    // Round 2 stages are ~2x as long and have significantly more turning (hairpins & S-sections).
    for (int s = 1; s <= 4; ++s) {
        CHECK(lengths[s + 4] >= 1.9f * lengths[s]);
        CHECK(turns[s + 4] > 1.7f * turns[s]);
    }

    const TerrainMaterial expected_mats[RallyCourse::kStageCount] = {
        TerrainMaterial::Tarmac, TerrainMaterial::Gravel, TerrainMaterial::Mud, TerrainMaterial::Ice,
        TerrainMaterial::Tarmac, TerrainMaterial::Gravel, TerrainMaterial::Mud, TerrainMaterial::Ice,
    };
    const real_t expected_pars[RallyCourse::kStageCount] = {
        18.0f, 20.0f, 21.0f, 22.0f, 40.0f, 44.0f, 46.0f, 48.0f,
    };
    for (int s = 1; s <= RallyCourse::kStageCount; ++s) {
        course.set_stage(s);
        CHECK(course.get_base_material() == expected_mats[s - 1]);
        CHECK(std::fabs(course.get_par_time() - expected_pars[s - 1]) < 0.1f);
        if (s == 4 || s == 8) {
            const RoutePose fin = course.sample_distance(course.get_finish_distance());
            const CourseSample lake = course.sample_point(fin.position);
            CHECK(lake.on_road);
            CHECK(lake.on_lake);
        }
    }
}

void test_material_tyre_handling_matrix() {
    const NodeRegistry reg = make_registry();

    auto run_straight = [&](int stage, TyreKind tyre) -> real_t {
        SceneTree tree;
        CHECK(load_scene_text(tree, reg, kTestStageScene));
        RallyCourse* course = find_rally_course(&tree);
        RallyStage* st = find_rally_stage(&tree);
        RallyCar* car = find_rally_car(&tree);
        course->set_stage(stage);
        car->set_tyre(tyre);
        st->reset_stage();
        tree.input().press("accelerate");
        for (int i = 0; i < 120; ++i) tree.step_physics();  // 2.0 s straight throttle
        return car->get_course_distance();
    };

    // On Tarmac (stage 1): Street > Gravel > Mud > Spiked
    const real_t tarmac_street = run_straight(1, TyreKind::Street);
    const real_t tarmac_gravel = run_straight(1, TyreKind::Gravel);
    const real_t tarmac_mud = run_straight(1, TyreKind::Mud);
    const real_t tarmac_spiked = run_straight(1, TyreKind::Spiked);
    CHECK(tarmac_street > tarmac_gravel + 20.0f);
    CHECK(tarmac_gravel > tarmac_mud + 10.0f);
    CHECK(tarmac_mud > tarmac_spiked + 5.0f);

    // On Gravel (stage 2): Gravel > Mud > Spiked > Street
    const real_t gravel_gravel = run_straight(2, TyreKind::Gravel);
    const real_t gravel_mud = run_straight(2, TyreKind::Mud);
    const real_t gravel_spiked = run_straight(2, TyreKind::Spiked);
    const real_t gravel_street = run_straight(2, TyreKind::Street);
    CHECK(gravel_gravel > gravel_mud + 8.0f);
    CHECK(gravel_mud > gravel_spiked + 5.0f);
    CHECK(gravel_spiked > gravel_street + 20.0f);

    // On Mud (stage 3): Mud > Gravel > Spiked > Street
    const real_t mud_mud = run_straight(3, TyreKind::Mud);
    const real_t mud_gravel = run_straight(3, TyreKind::Gravel);
    const real_t mud_spiked = run_straight(3, TyreKind::Spiked);
    const real_t mud_street = run_straight(3, TyreKind::Street);
    CHECK(mud_mud > mud_gravel + 25.0f);
    CHECK(mud_gravel > mud_spiked + 20.0f);
    CHECK(mud_spiked > mud_street + 20.0f);

    // On Ice (stage 4): Spiked > Gravel > Mud > Street
    const real_t ice_spiked = run_straight(4, TyreKind::Spiked);
    const real_t ice_gravel = run_straight(4, TyreKind::Gravel);
    const real_t ice_mud = run_straight(4, TyreKind::Mud);
    const real_t ice_street = run_straight(4, TyreKind::Street);
    CHECK(ice_spiked > ice_gravel + 60.0f);
    CHECK(ice_gravel > ice_mud + 5.0f);
    CHECK(ice_mud > ice_street + 15.0f);

    auto run_corner_slip = [&](int stage, TyreKind tyre, real_t* out_vel_angle) -> real_t {
        SceneTree tree;
        CHECK(load_scene_text(tree, reg, kTestStageScene));
        RallyCourse* course = find_rally_course(&tree);
        RallyStage* st = find_rally_stage(&tree);
        RallyCar* car = find_rally_car(&tree);
        course->set_stage(stage);
        car->set_tyre(tyre);
        st->reset_stage();
        tree.input().press("accelerate");
        for (int i = 0; i < 75; ++i) tree.step_physics();
        tree.input().press("move_right");
        real_t peak_slip = 0;
        for (int i = 0; i < 24; ++i) {
            tree.step_physics();
            if (car->get_slip_ratio() > peak_slip) peak_slip = car->get_slip_ratio();
        }
        *out_vel_angle = std::atan2(car->velocity.y, car->velocity.x);
        return peak_slip;
    };

    // Matching tyre slides less and carves corners sharper than mismatched tyres.
    real_t g_st_ang = 0, g_gr_ang = 0;
    real_t m_st_ang = 0, m_gr_ang = 0, m_md_ang = 0;
    real_t i_st_ang = 0, i_gr_ang = 0, i_sp_ang = 0;
    const real_t g_street = run_corner_slip(2, TyreKind::Street, &g_st_ang);
    const real_t g_gravel = run_corner_slip(2, TyreKind::Gravel, &g_gr_ang);
    const real_t m_street = run_corner_slip(3, TyreKind::Street, &m_st_ang);
    const real_t m_gravel = run_corner_slip(3, TyreKind::Gravel, &m_gr_ang);
    const real_t m_mud = run_corner_slip(3, TyreKind::Mud, &m_md_ang);
    (void)run_corner_slip(4, TyreKind::Street, &i_st_ang);
    const real_t i_gravel = run_corner_slip(4, TyreKind::Gravel, &i_gr_ang);
    const real_t i_spiked = run_corner_slip(4, TyreKind::Spiked, &i_sp_ang);
    CHECK(g_street > g_gravel + 0.10f);
    CHECK(g_gr_ang > g_st_ang + 0.10f);
    CHECK(m_street > m_mud + 0.08f);
    CHECK(m_gravel > m_mud + 0.05f);
    CHECK(m_md_ang > m_st_ang + 0.25f);
    CHECK(m_md_ang > m_gr_ang + 0.08f);
    CHECK(i_gravel > i_spiked + 0.10f);
    CHECK(i_sp_ang > i_st_ang + 0.50f);
    CHECK(i_sp_ang > i_gr_ang + 0.30f);
}

void test_surface_patch_override() {
    const NodeRegistry reg = make_registry();

    auto corner_on_patch = [&](TerrainMaterial patch_mat, bool apply_patch,
                               real_t* out_vel_angle, real_t* out_speed) -> real_t {
        SceneTree tree;
        CHECK(load_scene_text(tree, reg, kTestStageScene));
        RallyCourse* course = find_rally_course(&tree);
        RallyStage* st = find_rally_stage(&tree);
        RallyCar* car = find_rally_car(&tree);
        course->set_stage(1);
        car->set_tyre(TyreKind::Street);
        if (apply_patch) {
            course->add_surface_patch(450.0f, 950.0f, patch_mat);
        }
        st->reset_stage();
        tree.input().press("accelerate");
        for (int i = 0; i < 75; ++i) tree.step_physics();  // enters ~d=560
        CHECK(car->get_current_material() ==
              (apply_patch ? patch_mat : TerrainMaterial::Tarmac));
        if (out_speed) *out_speed = car->get_speed();
        tree.input().press("move_right");
        real_t peak_slip = 0;
        for (int i = 0; i < 24; ++i) {
            tree.step_physics();
            if (car->get_slip_ratio() > peak_slip) peak_slip = car->get_slip_ratio();
        }
        *out_vel_angle = std::atan2(car->velocity.y, car->velocity.x);
        return peak_slip;
    };

    real_t dry_ang = 0, dry_speed = 0, ice_ang = 0, mud_ang = 0, mud_speed = 0;
    const real_t dry_slip = corner_on_patch(TerrainMaterial::Tarmac, false, &dry_ang, &dry_speed);
    const real_t ice_slip = corner_on_patch(TerrainMaterial::Ice, true, &ice_ang, nullptr);
    const real_t mud_slip = corner_on_patch(TerrainMaterial::Mud, true, &mud_ang, &mud_speed);
    CHECK(ice_slip > dry_slip + 0.08f);
    CHECK(dry_ang > ice_ang + 0.40f);
    CHECK(mud_slip > dry_slip + 0.06f);
    CHECK(dry_speed > mud_speed + 30.0f);
}

void tap_action(SceneTree& tree, const char* action) {
    tree.input().press(action);
    tree.step_physics();
    tree.input().release(action);
    tree.step_physics();
}

void test_tyre_stage_cycling_and_restart() {
    const NodeRegistry reg = make_registry();
    SceneTree tree;
    CHECK(load_scene_text(tree, reg, kTestStageScene));
    RallyCourse* course = find_rally_course(&tree);
    RallyCar* car = find_rally_car(&tree);
    RallyStage* stage = find_rally_stage(&tree);
    Camera2D* cam = tree.get_current_camera();
    CHECK(course->get_stage() == 1);
    CHECK(car->get_tyre() == TyreKind::Street);
    CHECK(cam != nullptr);

    // Cycle tyres: Street -> Gravel -> Mud -> Spiked -> Street.
    tap_action(tree, "switch_tyres");
    CHECK(car->get_tyre() == TyreKind::Gravel);
    tap_action(tree, "switch_tyres");
    CHECK(car->get_tyre() == TyreKind::Mud);
    tap_action(tree, "switch_tyres");
    CHECK(car->get_tyre() == TyreKind::Spiked);
    tap_action(tree, "switch_tyres");
    CHECK(car->get_tyre() == TyreKind::Street);

    tap_action(tree, "switch_tyres");
    tap_action(tree, "switch_tyres");
    tap_action(tree, "switch_tyres");
    CHECK(car->get_tyre() == TyreKind::Spiked);

    // Switch through all 8 stages: 1 -> 2 -> ... -> 8 -> 1, preserving tyre and updating camera limits.
    tree.input().press("accelerate");
    for (int i = 0; i < 30; ++i) tree.step_physics();
    CHECK(car->get_course_distance() > 270.0f);

    const real_t expected_pars[RallyCourse::kStageCount] = {
        18.0f, 20.0f, 21.0f, 22.0f, 40.0f, 44.0f, 46.0f, 48.0f,
    };
    for (int s = 2; s <= RallyCourse::kStageCount; ++s) {
        tap_action(tree, "next_stage");
        CHECK(course->get_stage() == s);
        CHECK(car->get_tyre() == TyreKind::Spiked);
        CHECK(std::fabs(car->get_course_distance() - 260.0f) < 1.0f);
        CHECK(std::fabs(stage->get_time_remaining() - expected_pars[s - 1]) < 0.2f);
        if (cam) {
            CHECK(std::fabs(cam->limit_right - course->get_world_max().x) < 1.0f);
            CHECK(std::fabs(cam->limit_bottom - course->get_world_max().y) < 1.0f);
        }
    }

    // Wrap 8 -> 1.
    tap_action(tree, "next_stage");
    CHECK(course->get_stage() == 1);
    if (cam) {
        CHECK(std::fabs(cam->limit_right - 3440.0f) < 1.0f);
        CHECK(std::fabs(cam->limit_bottom - 1040.0f) < 1.0f);
    }

    // Restart preserves stage and Spiked tyre.
    tap_action(tree, "next_stage");
    tap_action(tree, "next_stage");
    CHECK(course->get_stage() == 3);
    for (int i = 0; i < 30; ++i) tree.step_physics();
    tap_action(tree, "restart");
    CHECK(course->get_stage() == 3);
    CHECK(car->get_tyre() == TyreKind::Spiked);
    CHECK(std::fabs(car->get_course_distance() - 260.0f) < 1.0f);
    CHECK(stage->get_time_remaining() > 20.8f);
}

void steer(SceneTree& tree, const RallyCourse* course, const RallyCar* car) {
        const real_t lookahead =
            std::min(course->get_length(), car->get_course_distance() + 85.0f);
        const RoutePose target = course->sample_distance(lookahead);
        const Vec2 to_target = target.position - car->position;
        const real_t desired = std::atan2(to_target.y, to_target.x);
        real_t diff = std::fmod(desired - car->get_heading() + 3.14159265f, 6.2831853f);
        if (diff < 0) diff += 6.2831853f;
        diff -= 3.14159265f;
        tree.input().set_action_strength("accelerate", std::fabs(diff) > 0.60f ? 0.35f : 1.0f);
        tree.input().set_action_strength("move_left", diff < -0.06f ? 1.0f : 0.0f);
        tree.input().set_action_strength("move_right", diff > 0.06f ? 1.0f : 0.0f);
}

void drive_stage(SceneTree& tree, const RallyCourse* course, RallyCar* car, const Match* match) {
    const int max_ticks = static_cast<int>(course->get_par_time() * 60.0f);
    for (int i = 0; i < max_ticks && match->is_playing(); ++i) {
        steer(tree, course, car);
        tree.step_physics();
    }
    tree.input().release_all();
}

void test_checkpoint_bonus() {
    const NodeRegistry reg = make_registry();
    SceneTree tree;
    CHECK(load_scene_text(tree, reg, kTestStageScene));
    RallyCourse* course = find_rally_course(&tree);
    RallyCar* car = find_rally_car(&tree);
    RallyStage* stage = find_rally_stage(&tree);
    course->set_stage(5);
    car->set_tyre(TyreKind::Street);
    stage->reset_stage();
    CHECK(stage->get_checkpoint_bonus() == 2.0f);

    int boosts = 0;
    for (int i = 0; i < 60 * 60 && stage->get_phase() == RallyStage::Phase::Racing; ++i) {
        steer(tree, course, car);
        const int crossed = stage->get_checkpoints_crossed();
        const real_t before = stage->get_time_remaining();
        tree.step_physics();
        if (stage->get_checkpoints_crossed() != crossed) {
            CHECK(stage->get_checkpoints_crossed() == crossed + 1);
            const real_t gained = stage->get_time_remaining() - before;
            CHECK(std::fabs(gained - (2.0f - 1.0f / 60.0f)) < 0.01f);
            ++boosts;
        }
    }
    tree.input().release_all();
    CHECK(stage->get_phase() == RallyStage::Phase::PracticeClear);
    CHECK(boosts == course->get_checkpoint_count() && boosts >= 4);
}

void test_win_all_eight_stages_and_timeout_loss() {
    const NodeRegistry reg = make_registry();

    // Loss on timeout.
    {
        SceneTree tree;
        CHECK(load_scene_text(tree, reg, kTestStageScene));
        Match* match = find_match(&tree);
        RallyStage* stage = find_rally_stage(&tree);
        for (int i = 0; i < 19 * 60; ++i) tree.step_physics();
        CHECK(match->phase == Match::Phase::Lost);
        CHECK(stage->get_time_remaining() == 0.0f);
    }

    // Win all 8 stages with an autopilot on its matching tyre.
    const TyreKind matching[RallyCourse::kStageCount] = {
        TyreKind::Street, TyreKind::Gravel, TyreKind::Mud, TyreKind::Spiked,
        TyreKind::Street, TyreKind::Gravel, TyreKind::Mud, TyreKind::Spiked,
    };
    for (int s = 1; s <= RallyCourse::kStageCount; ++s) {
        SceneTree tree;
        CHECK(load_scene_text(tree, reg, kTestStageScene));
        Match* match = find_match(&tree);
        RallyCourse* course = find_rally_course(&tree);
        RallyCar* car = find_rally_car(&tree);
        RallyStage* stage = find_rally_stage(&tree);
        course->set_stage(s);
        car->set_tyre(matching[s - 1]);
        stage->reset_stage();

        drive_stage(tree, course, car, match);
        if (match->phase != Match::Phase::Won || stage->get_time_to_spare() <= 3.0f) {
            std::printf("stage %d spare=%.2f\n", s, static_cast<double>(stage->get_time_to_spare()));
        }
        CHECK(match->phase == Match::Phase::Won);
        CHECK(stage->get_checkpoints_crossed() == course->get_checkpoint_count());
        CHECK(stage->get_time_to_spare() > 3.0f);
        CHECK(stage->get_phase() == RallyStage::Phase::PracticeClear);
        CHECK(stage->get_bank() == 0 && stage->get_leaderboard_rows().empty());
    }
}

class RallySaves : public SaveData {
public:
    std::string read_text(std::string_view name, size_t) const override {
        if (name.starts_with("online-outbox-")) return pending;
        CHECK(name == "time_to_spare-2");
        ++reads;
        return text;
    }
    bool write_text(std::string_view name, std::string_view data) override {
        if (name.starts_with("online-outbox-")) {
            pending = data;
            ++reports;
            return true;
        }
        CHECK(name == "time_to_spare-2");
        ++writes;
        text = data;
        return true;
    }
    std::string get_local_date() const override { return "2026-12-10"; }

    mutable int reads = 0;
    int writes = 0;
    int reports = 0;
    std::string text;
    std::string pending;
};

void wait_for_overlay(SceneTree& tree) {
    for (int i = 0; i < 40; ++i) tree.step_physics();
}

void choose_item(SceneTree& tree, RallyStage& stage, int item) {
    for (int i = 0; i < 6 && stage.get_shop_selection() != item; ++i) tap_action(tree, "move_down");
    CHECK(stage.get_shop_selection() == item);
    tap_action(tree, "ui_accept");
}

void test_campaign(const std::string& credential_path) {
    const NodeRegistry reg = make_registry();
    RallySaves saves;
    OnlineAccount account(nullptr, credential_path);
    CHECK(write_credential(credential_path, {"https://service.test", "p_test", "Pilot 1", "test-token"}));
    account.load();
    CHECK(account.is_signed_in());
    CHECK(delete_credential(credential_path));

    SceneTree tree;
    tree.saves = &saves;
    tree.score_reports = tree.get_root()->add_child<ScoreReporter>(account, saves);
    tree.registry = &reg;
    SceneError error;
    const bool loaded = tree.change_scene_now("res://scenes/time_to_spare.scene", &error);
    CHECK(loaded);
    if (!loaded) return;
    auto* course = find_rally_course(&tree);
    auto* car = find_rally_car(&tree);
    auto* stage = find_rally_stage(&tree);
    const auto* match = find_match(&tree);
    using Phase = RallyStage::Phase;

    CHECK(!stage->is_practice() && stage->reports_online());
    tap_action(tree, "switch_tyres");
    tap_action(tree, "next_stage");
    CHECK(course->get_stage() == 1 && car->get_tyre() == TyreKind::Street);
    CHECK(stage->get_retries_left() == 3);
    tap_action(tree, "restart");  // restarting mid-stage spends a retry
    CHECK(saves.reads == 0 && saves.writes == 0 && stage->get_retries_left() == 2);

    int64_t expected_bank = 0;
    const int64_t prices[] = {0, 40, 50, 60};
    for (int number = 1; number <= RallyCourse::kStageCount; ++number) {
        CHECK(course->get_stage() == number);
        drive_stage(tree, course, car, match);
        if (match->phase != Match::Phase::Won) {
            std::printf("campaign failed to clear stage %d\n", number);
            CHECK(match->phase == Match::Phase::Won);
            return;
        }
        expected_bank += std::lround(stage->get_time_to_spare() * 10);
        CHECK(stage->get_bank() == expected_bank);
        if (number == RallyCourse::kStageCount) break;

        CHECK(stage->get_phase() == Phase::ServicePark && saves.reads == 0 && saves.writes == 0);
        CHECK(saves.reports == 0 && stage->get_report_ticket() == 0);
        wait_for_overlay(tree);
        if (number == 1 && expected_bank < 100) {
            choose_item(tree, *stage, 4);
            CHECK(!stage->owns_engine_upgrade() && !car->has_engine_upgrade());
            CHECK(stage->get_bank() == expected_bank);
        }
        const int next_tyre = number % 4;
        const TyreKind kind = static_cast<TyreKind>(next_tyre);
        if (!stage->owns_tyre(kind)) expected_bank -= prices[next_tyre];
        choose_item(tree, *stage, next_tyre);
        CHECK(stage->owns_tyre(kind) && car->get_tyre() == kind);
        CHECK(stage->get_bank() == expected_bank);
        choose_item(tree, *stage, next_tyre);
        CHECK(stage->get_bank() == expected_bank);  // refitting is free

        if (number == 4) {
            choose_item(tree, *stage, 4);
            expected_bank -= 100;
            CHECK(stage->owns_engine_upgrade() && car->has_engine_upgrade());
            CHECK(stage->get_bank() == expected_bank);
            choose_item(tree, *stage, 4);
            CHECK(stage->owns_engine_upgrade() && !car->has_engine_upgrade());
            CHECK(stage->get_bank() == expected_bank);  // removing gives no refund
        } else if (number == 5) {
            CHECK(stage->owns_engine_upgrade() && !car->has_engine_upgrade());
            choose_item(tree, *stage, 4);
            CHECK(car->has_engine_upgrade() && stage->get_bank() == expected_bank);
        }

        if (number == 1) {
            // Gamepad confirms Continue with South, not the racing-mode shortcuts.
            for (int i = 0; i < 6 && stage->get_shop_selection() != 5; ++i) {
                tap_action(tree, "move_down");
            }
            CHECK(stage->get_shop_selection() == 5);
            tree.input().set_active_device(InputDevice::Gamepad);
            tap_action(tree, "accelerate");
            tap_action(tree, "restart");
            CHECK(stage->get_phase() == Phase::ServicePark);
            tap_action(tree, "ui_accept");
            tree.input().set_active_device(InputDevice::KeyboardMouse);
        } else {
            choose_item(tree, *stage, 5);
        }
        CHECK(stage->get_phase() == Phase::Racing);
        if (number == 1) {
            for (int i = 0; i < 21 * 60; ++i) tree.step_physics();
            CHECK(stage->get_phase() == Phase::TimeUp && stage->get_retries_left() == 1);
            CHECK(stage->get_bank() == expected_bank && saves.writes == 0 && saves.reports == 0);
            wait_for_overlay(tree);
            tap_action(tree, "restart");
            CHECK(stage->get_retries_left() == 1);  // the TIME UP spent it
            CHECK(stage->get_phase() == Phase::Racing && course->get_stage() == 2);
            CHECK(stage->get_bank() == expected_bank && car->get_tyre() == kind);
        }
    }
    CHECK(stage->get_phase() == Phase::Results && !stage->is_dnf());
    CHECK(stage->get_run_score() == rally_score(8, expected_bank));
    CHECK(saves.reads == 1 && saves.writes == 1 && saves.reports == 1);
    const auto report = tree.score_reports->get_report(stage->get_report_ticket());
    CHECK(report.state == ReportState::NoTransport);
    CHECK(saves.pending.find(encode_ranked_run({"time-to-spare", "1", rally_score(8, expected_bank), {}})) !=
          std::string::npos);
    CHECK(stage->get_placement().rank == 1 && stage->get_placement().run.index == 1);
    const auto& rows = stage->get_leaderboard_rows();
    CHECK(rows.size() == 1 && rows.front().score == rally_score(8, expected_bank));

    wait_for_overlay(tree);
    CHECK(saves.writes == 1 && saves.reports == 1);  // staying on the results cannot resubmit
    tap_action(tree, "restart");
    CHECK(stage->get_phase() == Phase::Racing && course->get_stage() == 1);
    CHECK(stage->get_bank() == 0 && car->get_tyre() == TyreKind::Street && !car->has_engine_upgrade());
    CHECK(!stage->owns_tyre(TyreKind::Spiked) && !stage->owns_engine_upgrade());
    CHECK(saves.writes == 1 && stage->get_retries_left() == 3);

    // Clear Stage 1, then run out of retries on Stage 2: a DNF still records
    // and reports, and ranks below the finish.
    drive_stage(tree, course, car, match);
    CHECK(stage->get_phase() == Phase::ServicePark);
    const int64_t dnf_bank = stage->get_bank();
    wait_for_overlay(tree);
    choose_item(tree, *stage, 5);
    for (int attempt = 0; attempt < 4; ++attempt) {
        CHECK(stage->get_phase() == Phase::Racing && course->get_stage() == 2);
        for (int i = 0; i < 21 * 60 && stage->get_phase() == Phase::Racing; ++i) tree.step_physics();
        if (attempt < 3) {
            CHECK(stage->get_phase() == Phase::TimeUp && stage->get_retries_left() == 2 - attempt);
            CHECK(saves.writes == 1 && saves.reports == 1);
            wait_for_overlay(tree);
            tap_action(tree, "restart");
        }
    }
    CHECK(stage->get_phase() == Phase::Results && stage->is_dnf());
    CHECK(stage->get_run_score() == rally_score(1, dnf_bank));
    CHECK(saves.writes == 2 && saves.reports == 2);
    CHECK(saves.pending.find(encode_ranked_run({"time-to-spare", "1", rally_score(1, dnf_bank), {}})) !=
          std::string::npos);
    CHECK(stage->get_placement().rank == 2);
    CHECK(format_rally_score(rally_score(1, dnf_bank)).starts_with("DNF S2"));
    CHECK(format_rally_score(rally_score(8, 123)) == "+12.3S");
}

void test_real_scene_headless() {
    const NodeRegistry reg = make_registry();
    SceneTree tree;
    tree.registry = &reg;
    tree.res_root = ".";
    SceneError err;
    const bool loaded = tree.change_scene_now("res://scenes/time_to_spare.scene", &err);
    if (!loaded) std::printf("scene error: %s\n", err.to_string().c_str());
    CHECK(loaded);
    if (!loaded) return;

    HeadlessPlatform platform(90);
    platform.script_input(0, "accelerate", 1);
    run(platform, tree);
    const RallyCar* car = find_rally_car(&tree);
    CHECK(car != nullptr);
    CHECK(car->get_course_distance() > 290.0f);
}

void test_swipe_driving() {
    const NodeRegistry reg = make_registry();
    SceneTree tree;
    tree.registry = &reg;
    tree.res_root = ".";
    SceneError err;
    CHECK(tree.change_scene_now("res://scenes/time_to_spare.scene", &err));
    RallyStage* stage = find_rally_stage(&tree);
    RallyCar* car = find_rally_car(&tree);
    CHECK(stage && car);
    if (!stage || !car) return;

    PointerState& pointer = tree.input().pointer();
    pointer.kind = PointerKind::Touch;
    pointer.down = true;
    pointer.position = {400, 320};
    tree.advance(tree.get_physics_delta());  // establish the swipe origin
    pointer.position = {404, 316};
    RallyInput sample = stage->read_local_input();
    CHECK(sample.steer == 0 && sample.throttle == 0 && sample.brake == 0);

    const Vec2 start = car->position;
    pointer.position = {400, 250};
    for (int i = 0; i < 30; ++i) tree.advance(tree.get_physics_delta());
    CHECK((car->position - start).length() > 5);
    const real_t speed = car->get_speed();

    pointer.position = {466, 286};
    sample = stage->read_local_input();
    CHECK(sample.steer == 1 && sample.throttle > 0 && sample.throttle < 1 && sample.brake == 0);
    pointer.position = {332, 390};
    sample = stage->read_local_input();
    CHECK(sample.steer == -1 && sample.throttle == 0 && sample.brake == 1);
    for (int i = 0; i < 4; ++i) tree.advance(tree.get_physics_delta());
    CHECK(car->get_speed() < speed);

    pointer.down = false;
    sample = stage->read_local_input();
    CHECK(sample.steer == 0 && sample.throttle == 0 && sample.brake == 0);
    pointer.down = true;
    pointer.position = {100, 210};
    sample = stage->read_local_input();
    CHECK(sample.steer == 0 && sample.throttle == 0 && sample.brake == 0);
    pointer.position = {100, 140};
    CHECK(stage->read_local_input().throttle == 1);
    pointer.cancelled = true;
    CHECK(stage->read_local_input().throttle == 0);

    // A finger still down after selecting a stage or retry cannot drive it.
    pointer.cancelled = false;
    stage->reset_stage();
    stage->read_local_input();
    pointer.position = {100, 70};
    CHECK(stage->read_local_input().throttle == 0);
    pointer.down = false;
    stage->read_local_input();
    pointer.kind = PointerKind::Pen;
    pointer.down = true;
    stage->read_local_input();
    pointer.position = {100, 140};
    CHECK(stage->read_local_input().brake == 1);
}

// The sheet has a picture every 11.25 degrees; the car faces its exact
// heading in between.
void test_car_faces_exact_heading() {
    SceneTree tree;
    const NodeRegistry reg = make_registry();
    tree.registry = &reg;
    tree.res_root = ".";
    SceneError error;
    const bool loaded = tree.change_scene_now("res://scenes/time_to_spare.scene", &error);
    CHECK(loaded);
    RallyCar* car = loaded ? find_rally_car(&tree) : nullptr;
    Node* node = car ? car->get_node("Sprite") : nullptr;
    const Sprite2D* sprite = node ? node->as_sprite2d() : nullptr;
    CHECK(sprite && sprite->hframes == 32);
    if (!sprite) return;
    constexpr real_t kTurn = 6.2831853f;
    const real_t column_turn = kTurn / static_cast<real_t>(sprite->hframes);
    for (int degrees = -400; degrees <= 400; ++degrees) {
        const real_t heading = static_cast<real_t>(degrees) * kTurn / 360;
        StateBuffer state;
        car->write_state(state);
        std::string bytes(state.as_string_view());
        std::memcpy(bytes.data() + 4 * sizeof(real_t), &heading, sizeof(heading));  // after position and velocity
        state.assign_bytes(bytes);
        CHECK(car->read_state(state));
        const real_t faced = static_cast<real_t>(sprite->get_frame_column()) * column_turn + sprite->rotation;
        CHECK(std::fabs(std::remainder(faced - heading, kTurn)) < 1e-3f);
        CHECK(std::fabs(sprite->rotation) <= column_turn / 2 + 1e-3f);
    }
}

// Autoplay drives the real scene through its input actions alone: every
// stage inside the clock, a tyre bought for a surface it suits, then the
// results.
void test_autoplay_rally() {
    const NodeRegistry reg = make_registry();
    SceneTree tree;
    tree.registry = &reg;
    tree.res_root = ".";
    tree.autoplay = true;
    SceneError err;
    CHECK(tree.change_scene_now("res://scenes/time_to_spare.scene", &err));
    auto* stage = find_rally_stage(&tree);
    auto* course = find_rally_course(&tree);
    if (!stage || !course) return;
    using Phase = RallyStage::Phase;
    int last_stage = 0;
    bool bought = false;
    for (int frame = 0; frame < 8 * 40 * 60 && stage->get_phase() != Phase::Results; ++frame) {
        tree.advance(1.0 / 60.0);
        const RallyCar* car = stage->get_local_car();
        if (course->get_stage() != last_stage && stage->get_phase() == Phase::Racing && car) {
            last_stage = course->get_stage();
            std::printf("autoplay: stage %d, bank %.1f s, tyre %s\n", last_stage,
                        static_cast<double>(stage->get_bank()) / 10.0, get_tyre_name(car->get_tyre()));
            if (car->get_tyre() != TyreKind::Street) bought = true;
        }
        if (stage->get_phase() == Phase::TimeUp) {
            std::printf("autoplay: timed out on stage %d at %.0f of %.0f\n", course->get_stage(),
                        static_cast<double>(car ? car->get_course_distance() : 0),
                        static_cast<double>(course->get_length()));
            break;
        }
    }
    CHECK(stage->get_phase() == Phase::Results);
    CHECK(stage->local().completed_stages == RallyCourse::kStageCount);
    CHECK(bought);
}

void test_engine_upgrade_acceleration() {
    const NodeRegistry reg = make_registry();
    SceneTree tree;
    if (!load_scene_text(tree, reg, kTestStageScene)) {
        CHECK(false);
        return;
    }
    auto* car = find_rally_car(&tree);
    auto* stage = find_rally_stage(&tree);
    auto launch = [&](bool upgraded) {
        car->set_engine_upgraded(upgraded);
        stage->reset_stage();
        tree.input().press("accelerate");
        for (int i = 0; i < 24; ++i) tree.step_physics();
        return car->get_speed();
    };
    const real_t stock = launch(false);
    CHECK(stock > 0);
    CHECK(std::fabs(launch(true) - stock * 1.15f) < 0.01f);
    CHECK(std::fabs(launch(false) - stock) < 0.01f);
}

void test_keyboard_and_trigger_throttle_parity() {
    const NodeRegistry reg = make_registry();

    auto run_input = [&](bool use_triggers, real_t* out_dist, real_t* out_speed_end) {
        SceneTree tree;
        CHECK(load_scene_text(tree, reg, kTestStageScene));
        RallyCar* car = find_rally_car(&tree);
        if (use_triggers) {
            tree.input().gamepad().connected = true;
            tree.input().gamepad().right_trigger = 1.0f;
        } else {
            tree.input().press("move_up");
            tree.input().press("accelerate");
        }
        for (int i = 0; i < 90; ++i) tree.step_physics();
        *out_dist = car->get_course_distance();
        if (use_triggers) {
            tree.input().gamepad().right_trigger = 0.0f;
            tree.input().gamepad().left_trigger = 1.0f;
        } else {
            tree.input().release("move_up");
            tree.input().release("accelerate");
            tree.input().press("move_down");
            tree.input().press("brake");
        }
        for (int i = 0; i < 45; ++i) tree.step_physics();
        *out_speed_end = car->get_speed();
    };

    real_t key_dist = 0, key_speed = 0;
    real_t pad_dist = 0, pad_speed = 0;
    run_input(false, &key_dist, &key_speed);
    run_input(true, &pad_dist, &pad_speed);
    CHECK(std::fabs(key_dist - pad_dist) < 1e-3f);
    CHECK(std::fabs(key_speed - pad_speed) < 1e-3f);
}

// A second car on slot 1 driven by commands: its own clock and checkpoints,
// no reaction to the local controls, and its finish leaves the local
// driver's stage running. The camera follows whichever slot it is given.
void test_two_cars_on_one_stage() {
    const NodeRegistry reg = make_registry();
    std::string scene(kTestStageScene);
    scene += R"(
[node name="Rival" type="RallyCar" parent="."]
slot = 1
local_input = false
start_distance = 220
)";
    SceneTree tree;
    CHECK(load_scene_text(tree, reg, scene));
    RallyCourse* course = find_rally_course(&tree);
    RallyStage* stage = find_rally_stage(&tree);
    RallyCar* local = find_rally_car(&tree, 0);
    RallyCar* rival = find_rally_car(&tree, 1);
    auto* cam = static_cast<RallyCamera*>(tree.get_current_camera());
    CHECK(local && rival && local != rival && cam);
    if (!local || !rival || !cam) return;
    CHECK(stage->get_driver_count() == 2 && stage->get_local_car() == local);
    CHECK(local->reads_local_input() && !rival->reads_local_input());
    CHECK(find_rally_car(&tree, 2) == nullptr && stage->get_driver(2) == nullptr);

    // The local accelerator moves only the local car.
    tree.input().press("accelerate");
    for (int i = 0; i < 60; ++i) tree.step_physics();
    tree.input().release_all();
    CHECK(local->get_course_distance() > 280.0f);
    CHECK(std::fabs(rival->get_course_distance() - 220.0f) < 1.0f);
    const RallyDriver* local_driver = stage->get_driver(0);
    const RallyDriver* rival_driver = stage->get_driver(1);
    CHECK(local_driver->time_remaining == rival_driver->time_remaining);

    // The rival drives a full stage from commands while the local car sits.
    auto command_for = [&](const RallyCar& car) {
        const real_t lookahead = std::min(course->get_length(), car.get_course_distance() + 85.0f);
        const Vec2 to_target = course->sample_distance(lookahead).position - car.position;
        real_t diff = std::fmod(std::atan2(to_target.y, to_target.x) - car.get_heading() + 3.14159265f,
                                6.2831853f);
        if (diff < 0) diff += 6.2831853f;
        diff -= 3.14159265f;
        RallyInput command;
        command.throttle = std::fabs(diff) > 0.60f ? 0.35f : 1.0f;
        command.steer = diff < -0.06f ? -1.0f : (diff > 0.06f ? 1.0f : 0.0f);
        return command;
    };
    stage->reset_stage();
    CHECK(std::fabs(rival->get_course_distance() - 220.0f) < 1.0f);
    int rival_checkpoints = 0;
    for (int i = 0; i < 17 * 60 && rival_driver->on_stage; ++i) {
        rival->set_command(command_for(*rival));
        tree.step_physics();
        rival_checkpoints = std::max(rival_checkpoints, rival_driver->checkpoints_crossed);
    }
    CHECK(!rival_driver->on_stage && rival_driver->time_to_spare > 0.0f);
    CHECK(rival_checkpoints == course->get_checkpoint_count());
    CHECK(stage->get_checkpoints_crossed() == 0 && local_driver->on_stage);
    CHECK(stage->get_phase() == RallyStage::Phase::Racing);
    CHECK(local_driver->time_remaining < rival_driver->time_remaining);
    CHECK(std::fabs(local->get_course_distance() - 260.0f) < 1.0f);

    // The camera follows the slot it is given.
    CHECK((cam->position - local->position).length() < 1.0f);
    cam->set_slot(1);
    cam->snap();
    CHECK((cam->position - rival->position).length() < 103.0f);  // lead up to 95, shake up to 7
    CHECK((cam->position - local->position).length() > 1000.0f);
}

// Hashes the solo car, clock, bank and camera every tick across two stages,
// a Service Park visit, gamepad input and a retry. Two runs must agree, and
// the printed value is compared before and after refactors that must not
// change solo play.
uint64_t solo_rally_fingerprint() {
    const NodeRegistry reg = make_registry();
    RallySaves saves;
    SceneTree tree;
    tree.saves = &saves;
    tree.registry = &reg;
    SceneError error;
    if (!tree.change_scene_now("res://scenes/time_to_spare.scene", &error)) return 0;
    auto* course = find_rally_course(&tree);
    auto* car = find_rally_car(&tree);
    auto* stage = find_rally_stage(&tree);
    const auto* match = find_match(&tree);
    Camera2D* cam = tree.get_current_camera();
    if (!course || !car || !stage || !match || !cam) return 0;

    uint64_t hash = 1469598103934665603ull;
    auto mix = [&](const void* data, size_t size) {
        const auto* bytes = static_cast<const unsigned char*>(data);
        for (size_t i = 0; i < size; ++i) {
            hash ^= bytes[i];
            hash *= 1099511628211ull;
        }
    };
    auto sample = [&]() {
        const real_t values[] = {car->position.x, car->position.y, car->get_heading(),
                                 car->velocity.x,  car->velocity.y,  car->get_slip_ratio(),
                                 stage->get_time_remaining(), cam->position.x, cam->position.y};
        mix(values, sizeof values);
        const int64_t ints[] = {stage->get_bank(), stage->get_checkpoints_crossed(),
                                static_cast<int64_t>(stage->get_phase()), course->get_stage(),
                                static_cast<int64_t>(car->get_tyre()), stage->get_retries_left()};
        mix(ints, sizeof ints);
    };
    auto step = [&]() {
        tree.step_physics();
        sample();
    };

    // Stage 1 on the keyboard autopilot, with a burst of analog steering
    // and trigger throttle part way.
    const int max_ticks = static_cast<int>(course->get_par_time() * 60.0f);
    for (int i = 0; i < max_ticks && match->is_playing(); ++i) {
        steer(tree, course, car);
        if (i == 200) {
            tree.input().gamepad().connected = true;
            tree.input().gamepad().left_stick.x = 0.35f;
            tree.input().gamepad().right_trigger = 0.6f;
        } else if (i == 240) {
            tree.input().gamepad().left_stick.x = 0.0f;
            tree.input().gamepad().right_trigger = 0.0f;
            tree.input().gamepad().connected = false;
        }
        step();
    }
    tree.input().release_all();
    if (stage->get_phase() != RallyStage::Phase::ServicePark) return 0;

    // Service Park: buy Gravel tyres, then continue.
    for (int i = 0; i < 40; ++i) step();
    for (int i = 0; i < 6 && stage->get_shop_selection() != 1; ++i) tap_action(tree, "move_down");
    tap_action(tree, "ui_accept");
    sample();
    for (int i = 0; i < 6 && stage->get_shop_selection() != 5; ++i) tap_action(tree, "move_down");
    tap_action(tree, "ui_accept");
    sample();

    // Part of Stage 2, a handbrake turn, then a retry.
    for (int i = 0; i < 420 && match->is_playing(); ++i) {
        steer(tree, course, car);
        if (i >= 300 && i < 330) tree.input().press("handbrake");
        else tree.input().release("handbrake");
        step();
    }
    tree.input().release_all();
    tap_action(tree, "restart");
    for (int i = 0; i < 90; ++i) {
        steer(tree, course, car);
        step();
    }
    return hash;
}

void test_solo_fingerprint() {
    const uint64_t first = solo_rally_fingerprint();
    const uint64_t second = solo_rally_fingerprint();
    CHECK(first != 0);
    CHECK(first == second);
    std::printf("rally solo fingerprint: %016llx\n", static_cast<unsigned long long>(first));
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    test_all_eight_stages_and_geometry();
    test_material_tyre_handling_matrix();
    test_surface_patch_override();
    test_tyre_stage_cycling_and_restart();
    test_win_all_eight_stages_and_timeout_loss();
    test_checkpoint_bonus();
    test_campaign(argv[1]);
    test_real_scene_headless();
    test_car_faces_exact_heading();
    test_swipe_driving();
    test_autoplay_rally();
    test_engine_upgrade_acceleration();
    test_keyboard_and_trigger_throttle_parity();
    test_two_cars_on_one_stage();
    test_solo_fingerprint();
    if (g_failures > 0) {
        std::printf("%d failures\n", g_failures);
        return 1;
    }
    std::printf("all rally tests passed\n");
    return 0;
}

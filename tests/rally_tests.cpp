// Time to Spare multi-surface rally tests: 3-stage course sampling,
// 3x3 terrain-material x tyre handling matrix, localized surface patches,
// tyre/stage cycling + restart, autopilot clears on all 3 stages, and timeout.

#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>

#include "engine/camera_2d.h"
#include "engine/node2d.h"
#include "engine/platform_headless.h"
#include "engine/scene_file.h"
#include "engine/scene_tree.h"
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
[node name="Camera2D" type="Camera2D" parent="."]
limit_left = 0
limit_top = 0
limit_right = 3440
limit_bottom = 1040
[node name="Stage" type="RallyStage" parent="."]
)";

void test_three_stages_and_sampling() {
    RallyCourse course;
    for (int s = 1; s <= 3; ++s) {
        course.set_stage(s);
        CHECK(course.get_stage() == s);
        CHECK(course.get_length() > 3000.0f);
        CHECK(course.get_finish_distance() > course.get_checkpoint_distance());
        CHECK(course.get_checkpoint_distance() > course.get_start_distance());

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
    }

    course.set_stage(1);
    CHECK(course.get_base_material() == TerrainMaterial::Tarmac);
    CHECK(std::fabs(course.get_par_time() - 18.0f) < 0.1f);

    course.set_stage(2);
    CHECK(course.get_base_material() == TerrainMaterial::Gravel);
    CHECK(std::fabs(course.get_par_time() - 20.0f) < 0.1f);

    course.set_stage(3);
    CHECK(course.get_base_material() == TerrainMaterial::Ice);
    CHECK(std::fabs(course.get_par_time() - 22.0f) < 0.1f);
    const RoutePose fin = course.sample_distance(course.get_finish_distance());
    const CourseSample lake = course.sample_point(fin.position);
    CHECK(lake.on_road);
    CHECK(lake.on_lake);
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
        st->reset_run();
        tree.input().press("accelerate");
        for (int i = 0; i < 120; ++i) tree.step_physics();  // 2.0 s straight throttle
        return car->get_course_distance();
    };

    // On Tarmac: Street > Gravel > Spiked
    const real_t tarmac_street = run_straight(1, TyreKind::Street);
    const real_t tarmac_gravel = run_straight(1, TyreKind::Gravel);
    const real_t tarmac_spiked = run_straight(1, TyreKind::Spiked);
    CHECK(tarmac_street > tarmac_gravel + 20.0f);
    CHECK(tarmac_gravel > tarmac_spiked + 20.0f);

    // On Gravel: Gravel > Spiked > Street
    const real_t gravel_gravel = run_straight(2, TyreKind::Gravel);
    const real_t gravel_spiked = run_straight(2, TyreKind::Spiked);
    const real_t gravel_street = run_straight(2, TyreKind::Street);
    CHECK(gravel_gravel > gravel_spiked + 15.0f);
    CHECK(gravel_spiked > gravel_street + 20.0f);

    // On Ice: Spiked > Gravel > Street
    const real_t ice_spiked = run_straight(3, TyreKind::Spiked);
    const real_t ice_gravel = run_straight(3, TyreKind::Gravel);
    const real_t ice_street = run_straight(3, TyreKind::Street);
    CHECK(ice_spiked > ice_gravel + 60.0f);
    CHECK(ice_gravel > ice_street + 30.0f);

    auto run_corner_slip = [&](int stage, TyreKind tyre, real_t* out_vel_angle) -> real_t {
        SceneTree tree;
        CHECK(load_scene_text(tree, reg, kTestStageScene));
        RallyCourse* course = find_rally_course(&tree);
        RallyStage* st = find_rally_stage(&tree);
        RallyCar* car = find_rally_car(&tree);
        course->set_stage(stage);
        car->set_tyre(tyre);
        st->reset_run();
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
    real_t g_st_ang = 0, g_gr_ang = 0, i_st_ang = 0, i_gr_ang = 0, i_sp_ang = 0;
    const real_t g_street = run_corner_slip(2, TyreKind::Street, &g_st_ang);
    const real_t g_gravel = run_corner_slip(2, TyreKind::Gravel, &g_gr_ang);
    (void)run_corner_slip(3, TyreKind::Street, &i_st_ang);
    const real_t i_gravel = run_corner_slip(3, TyreKind::Gravel, &i_gr_ang);
    const real_t i_spiked = run_corner_slip(3, TyreKind::Spiked, &i_sp_ang);
    CHECK(g_street > g_gravel + 0.10f);
    CHECK(g_gr_ang > g_st_ang + 0.10f);
    CHECK(i_gravel > i_spiked + 0.10f);
    CHECK(i_sp_ang > i_st_ang + 0.50f);
    CHECK(i_sp_ang > i_gr_ang + 0.30f);
}

void test_surface_patch_override() {
    const NodeRegistry reg = make_registry();

    auto corner_on_patch = [&](bool with_ice_patch, real_t* out_vel_angle) -> real_t {
        SceneTree tree;
        CHECK(load_scene_text(tree, reg, kTestStageScene));
        RallyCourse* course = find_rally_course(&tree);
        RallyStage* st = find_rally_stage(&tree);
        RallyCar* car = find_rally_car(&tree);
        course->set_stage(1);
        car->set_tyre(TyreKind::Street);
        if (with_ice_patch) {
            course->add_surface_patch(450.0f, 950.0f, TerrainMaterial::Ice);
        }
        st->reset_run();
        tree.input().press("accelerate");
        for (int i = 0; i < 75; ++i) tree.step_physics();  // enters ~d=560
        CHECK(car->get_current_material() ==
              (with_ice_patch ? TerrainMaterial::Ice : TerrainMaterial::Tarmac));
        tree.input().press("move_right");
        real_t peak_slip = 0;
        for (int i = 0; i < 24; ++i) {
            tree.step_physics();
            if (car->get_slip_ratio() > peak_slip) peak_slip = car->get_slip_ratio();
        }
        *out_vel_angle = std::atan2(car->velocity.y, car->velocity.x);
        return peak_slip;
    };

    real_t dry_ang = 0, patch_ang = 0;
    const real_t dry_slip = corner_on_patch(false, &dry_ang);
    const real_t patch_slip = corner_on_patch(true, &patch_ang);
    CHECK(patch_slip > dry_slip + 0.08f);
    CHECK(dry_ang > patch_ang + 0.40f);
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
    CHECK(course->get_stage() == 1);
    CHECK(car->get_tyre() == TyreKind::Street);

    // Cycle tyres: Street -> Gravel -> Spiked -> Street.
    tap_action(tree, "switch_tyres");
    CHECK(car->get_tyre() == TyreKind::Gravel);

    tap_action(tree, "switch_tyres");
    CHECK(car->get_tyre() == TyreKind::Spiked);

    // Switch stage: 1 -> 2 -> 3 -> 1, preserving tyre and resetting timer/position.
    tree.input().press("accelerate");
    for (int i = 0; i < 30; ++i) tree.step_physics();
    CHECK(car->get_course_distance() > 270.0f);

    tap_action(tree, "next_stage");
    CHECK(course->get_stage() == 2);
    CHECK(car->get_tyre() == TyreKind::Spiked);
    CHECK(std::fabs(car->get_course_distance() - 260.0f) < 1.0f);
    CHECK(std::fabs(stage->get_time_remaining() - 20.0f) < 0.2f);

    tap_action(tree, "next_stage");
    CHECK(course->get_stage() == 3);
    CHECK(std::fabs(stage->get_time_remaining() - 22.0f) < 0.2f);

    // Restart preserves stage 3 and Spiked tyre.
    for (int i = 0; i < 30; ++i) tree.step_physics();
    tap_action(tree, "restart");
    CHECK(course->get_stage() == 3);
    CHECK(car->get_tyre() == TyreKind::Spiked);
    CHECK(std::fabs(car->get_course_distance() - 260.0f) < 1.0f);
    CHECK(stage->get_time_remaining() > 21.8f);
}

void test_win_all_three_stages_and_timeout_loss() {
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

    // Win each of the 3 stages with an autopilot on its matching tyre.
    const TyreKind matching[3] = {TyreKind::Street, TyreKind::Gravel, TyreKind::Spiked};
    for (int s = 1; s <= 3; ++s) {
        SceneTree tree;
        CHECK(load_scene_text(tree, reg, kTestStageScene));
        Match* match = find_match(&tree);
        RallyCourse* course = find_rally_course(&tree);
        RallyCar* car = find_rally_car(&tree);
        RallyStage* stage = find_rally_stage(&tree);
        course->set_stage(s);
        car->set_tyre(matching[s - 1]);
        stage->reset_run();

        tree.input().press("accelerate");
        const int max_ticks = static_cast<int>(course->get_par_time() * 60.0f);
        for (int i = 0; i < max_ticks && match->is_playing(); ++i) {
            const real_t lookahead =
                std::min(course->get_length(), car->get_course_distance() + 90.0f);
            const RoutePose target = course->sample_distance(lookahead);
            const Vec2 to_target = target.position - car->position;
            const real_t desired = std::atan2(to_target.y, to_target.x);
            real_t diff = std::fmod(desired - car->get_heading() + 3.14159265f, 6.2831853f);
            if (diff < 0) diff += 6.2831853f;
            diff -= 3.14159265f;
            tree.input().set_action_strength("move_left", diff < -0.06f ? 1.0f : 0.0f);
            tree.input().set_action_strength("move_right", diff > 0.06f ? 1.0f : 0.0f);
            tree.step_physics();
        }
        CHECK(match->phase == Match::Phase::Won);
        CHECK(stage->has_crossed_checkpoint());
        CHECK(stage->get_time_to_spare() > 3.0f);
    }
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

}  // namespace

int main() {
    test_three_stages_and_sampling();
    test_material_tyre_handling_matrix();
    test_surface_patch_override();
    test_tyre_stage_cycling_and_restart();
    test_win_all_three_stages_and_timeout_loss();
    test_real_scene_headless();
    test_keyboard_and_trigger_throttle_parity();
    if (g_failures > 0) {
        std::printf("%d failures\n", g_failures);
        return 1;
    }
    std::printf("all rally tests passed\n");
    return 0;
}

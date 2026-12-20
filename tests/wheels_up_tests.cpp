#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>

#include "engine/input.h"
#include "engine/scene_file.h"
#include "engine/scene_tree.h"
#include "game/common.h"
#include "game/scenes.h"
#include "games/wheels_up/flight.h"
#include "games/wheels_up/pursuit.h"

using namespace pocket;

namespace {

int failures = 0;
#define CHECK(cond) do {                                                        \
    if (!(cond)) {                                                              \
        std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                 \
        ++failures;                                                             \
    }                                                                           \
} while (0)

struct FlightTest {
    SceneTree tree;
    WheelsUpJet* jet = nullptr;

    bool load(const char* path, const Vec2* spawn = nullptr, real_t heading_degrees = 0,
              const Vec2* obstacle = nullptr) {
        NodeRegistry registry;
        register_engine_types(registry);
        register_common_types(registry);
        register_wheels_up_types(registry);
        SceneError error;
        auto scene = load_scene_file(path, registry, &error);
        if (!scene) {
            std::printf("%s\n", error.to_string().c_str());
            ++failures;
            return false;
        }
        jet = static_cast<WheelsUpJet*>(scene->get_node("Jet"));
        CHECK(jet);
        if (!jet) return false;
        if (spawn) {
            jet->position = *spawn;
            CHECK(jet->set("heading_degrees", Value::of(heading_degrees)));
        }
        if (obstacle) {
            Node* hangar = scene->get_node("Hangar");
            CHECK(hangar && hangar->as_node2d());
            if (!hangar || !hangar->as_node2d()) return false;
            hangar->as_node2d()->position = *obstacle;
        }
        tree.get_root()->add_child(std::move(scene));
        return true;
    }

    void step(int ticks = 1) {
        for (int i = 0; i < ticks; ++i) tree.step_physics();
    }
};

using Phase = WheelsUpJet::Phase;

void test_takeoff_conditions(const char* path) {
    const Vec2 eastbound{420, 410};
    FlightTest slow;
    if (!slow.load(path, &eastbound)) return;
    slow.tree.input().press("move_up");
    slow.step(40);
    CHECK(slow.jet->is_lined_up());
    CHECK(slow.jet->get_speed() > 0 && slow.jet->get_speed() < WheelsUpJet::takeoff_speed);
    CHECK(slow.jet->get_phase() == Phase::Taxi);
    slow.step(80);
    CHECK(slow.jet->get_phase() == Phase::Flying);

    const Vec2 off_runway{1100, 520};
    FlightTest grass;
    if (!grass.load(path, &off_runway)) return;
    grass.tree.input().press("move_up");
    grass.step(180);
    CHECK(grass.jet->position.x > off_runway.x + 200);
    CHECK(grass.jet->get_phase() == Phase::Taxi);
    CHECK(grass.jet->get_altitude() == 0);

    const Vec2 westbound{1400, 410};
    FlightTest backwards;
    if (!backwards.load(path, &westbound, 180)) return;
    backwards.tree.input().press("move_up");
    backwards.step(125);
    CHECK(backwards.jet->get_speed() >= WheelsUpJet::takeoff_speed);
    CHECK(backwards.jet->get_phase() == Phase::Taxi);
    CHECK(!backwards.jet->is_lined_up());
}

void test_obstacle_clearance(const char* path) {
    const Vec2 taxi_obstacle{460, 620};
    FlightTest ground;
    if (!ground.load(path, nullptr, 0, &taxi_obstacle)) return;
    ground.tree.input().press("move_up");
    ground.step(160);
    CHECK(ground.jet->get_phase() == Phase::Taxi);
    CHECK(ground.jet->position.y > 705 && ground.jet->position.y < 735);

    const Vec2 runway_spawn{550, 410};
    const Vec2 near_obstacle{870, 410};
    FlightTest low;
    if (!low.load(path, &runway_spawn, 0, &near_obstacle)) return;
    low.tree.input().press("move_up");
    low.step(165);
    CHECK(low.jet->get_phase() == Phase::Failed);
    CHECK(low.jet->get_altitude() > 0 && !low.jet->has_ground_clearance());
    low.tree.input().press("restart");
    low.step();
    CHECK(low.jet->get_phase() == Phase::Taxi);
    CHECK(low.jet->position == runway_spawn);
    CHECK(low.jet->get_speed() == 0 && low.jet->get_altitude() == 0);
    CHECK(low.jet->collision_mask != 0);

    const Vec2 distant_obstacle{1110, 410};
    FlightTest high;
    if (!high.load(path, &runway_spawn, 0, &distant_obstacle)) return;
    high.tree.input().press("move_up");
    high.step(205);
    CHECK(high.jet->get_phase() == Phase::Flying);
    CHECK(high.jet->has_ground_clearance());
    CHECK(high.jet->position.x > distant_obstacle.x + 80);
    CHECK(high.jet->collision_layer == 0 && high.jet->collision_mask == 0);
    high.tree.input().press("restart");
    high.step();
    CHECK(high.jet->collision_layer != 0 && high.jet->collision_mask != 0);
}

void fly_from_apron(SceneTree& tree, WheelsUpJet& jet, real_t bank_x) {
    Input& input = tree.input();
    const auto step = [&tree](int count = 1) {
        for (int i = 0; i < count; ++i) tree.step_physics();
    };
    CHECK(jet.get_phase() == Phase::Taxi);

    // Taxi up to runway 09 and brake so the turn stays in the takeoff lane.
    input.press("move_up");
    for (int i = 0; i < 300 && jet.position.y > 460; ++i) step();
    CHECK(jet.position.y <= 460);
    input.release("move_up");
    input.press("move_down");
    step(40);
    CHECK(jet.get_speed() == 0);
    input.release("move_down");
    input.press("accelerate");
    input.gamepad().connected = true;
    input.gamepad().left_stick.x = 1;
    for (int i = 0; i < 90 && jet.get_heading() < -0.04f; ++i) step();
    input.gamepad().left_stick.x = 0;
    CHECK(std::abs(jet.get_heading()) < 0.1f);
    CHECK(jet.is_lined_up());

    // Lift off, bank right, then head west over the town marker.
    for (int i = 0; i < 250 && jet.position.x < bank_x; ++i) step();
    CHECK(jet.get_phase() == Phase::Flying);
    CHECK(jet.has_ground_clearance());
    input.press("move_right");
    for (int i = 0; i < 210 && std::abs(jet.get_heading()) < 3.10f; ++i) step();
    input.release("move_right");
    input.release("accelerate");
    // A wide turn brings the jet south, then west.
    for (int i = 0; i < 1100 && jet.get_phase() == Phase::Flying; ++i) step();
    CHECK(jet.get_phase() == Phase::Finished);
    const Vec2 finish = jet.position;
    step(40);
    CHECK(jet.position == finish);
}

void test_escape_from_apron(const char* path) {
    FlightTest flight;
    if (!flight.load(path)) return;
    const Vec2 spawn = flight.jet->position;
    fly_from_apron(flight.tree, *flight.jet, 1100);
    flight.tree.input().press("restart");
    flight.step();
    CHECK(flight.jet->get_phase() == Phase::Taxi);
    CHECK(flight.jet->position == spawn);
}

struct EscapeTest {
    NodeRegistry registry;
    SceneTree tree;
    CharacterBody2D* car = nullptr;
    CharacterBody2D* driver = nullptr;
    WheelsUpJet* jet = nullptr;
    WheelsUpPursuit* pursuit = nullptr;
    CharacterBody2D* cruiser = nullptr;
    CharacterBody2D* jeep = nullptr;

    bool load(const char* path) {
        register_engine_types(registry);
        register_common_types(registry);
        register_wheels_up_types(registry);
        register_wheels_up_escape_types(registry);
        register_wheels_up_pursuit_types(registry);
        tree.registry = &registry;
        SceneError error;
        if (!tree.change_scene_now(path, &error)) {
            std::printf("%s\n", error.to_string().c_str());
            ++failures;
            return false;
        }
        Node* scene = tree.get_current_scene();
        car = static_cast<CharacterBody2D*>(scene->get_node("Car"));
        driver = static_cast<CharacterBody2D*>(scene->get_node("Driver"));
        jet = static_cast<WheelsUpJet*>(scene->get_node("Jet"));
        pursuit = static_cast<WheelsUpPursuit*>(scene->get_node("Pursuit"));
        cruiser = static_cast<CharacterBody2D*>(scene->get_node("Cruiser"));
        jeep = static_cast<CharacterBody2D*>(scene->get_node("Jeep"));
        CHECK(car && driver && jet && pursuit && cruiser && jeep);
        return car && driver && jet && pursuit && cruiser && jeep;
    }

    Node* get_controlled_body() const {
        const auto players = tree.get_nodes_in_group("players");
        CHECK(players.size() == 1);
        return players.size() == 1 ? players.front() : nullptr;
    }

    void step(int count = 1) {
        for (int i = 0; i < count; ++i) tree.step_physics();
    }

    void interact() {
        tree.input().press("interact");
        step();
        tree.input().release("interact");
        step();
    }

    void steal_car() {
        driver->position = car->position + Vec2{0, 29};
        interact();
        CHECK(get_controlled_body() == car);
    }

    Block* add_wall(Vec2 at) {
        auto* wall = tree.get_current_scene()->add_child<Block>();
        wall->position = at;
        CHECK(wall->set("size", Value::of(Vec2{72, 12})));
        return wall;
    }
};

void test_exit_rules(const char* path) {
    EscapeTest run;
    if (!run.load(path)) return;
    run.steal_car();
    Input& input = run.tree.input();
    CHECK(run.get_controlled_body() == run.car);
    CHECK(!run.driver->visible && run.driver->collision_layer == 0);
    CHECK(run.cruiser->set("top_speed", Value::of(0)));
    const Vec2 parked_jet = run.jet->position;
    input.press("move_up");
    run.step(45);
    CHECK(run.car->velocity.length() > 80);
    CHECK(run.jet->position == parked_jet);
    run.interact();
    CHECK(run.get_controlled_body() == run.car);
    input.release("move_up");
    run.step(150);
    run.add_wall(run.car->position + Vec2{0, -29});
    Block* southern_wall = run.add_wall(run.car->position + Vec2{0, 29});
    run.interact();
    CHECK(run.get_controlled_body() == run.car);
    CHECK(!run.driver->visible);
    southern_wall->position.y += 100;
    run.interact();
    CHECK(run.get_controlled_body() == run.driver);
    CHECK(run.driver->visible && run.driver->position.y > run.car->position.y);
    CHECK(run.car->velocity == Vec2{});
    run.interact();
    CHECK(run.get_controlled_body() == run.car);
    CHECK(!run.driver->visible && run.driver->collision_mask == 0);
}

void set_stick_axes(Input& input, Vec2 axes) {
    input.set_action_strength("move_right", std::max(0.0f, axes.x));
    input.set_action_strength("move_left", std::max(0.0f, -axes.x));
    input.set_action_strength("move_down", std::max(0.0f, axes.y));
    input.set_action_strength("move_up", std::max(0.0f, -axes.y));
}

void drive_to(EscapeTest& run, Vec2 waypoint, real_t top_speed = 160) {
    Input& input = run.tree.input();
    for (int i = 0; i < 2200 && !run.pursuit->is_caught(); ++i) {
        const Vec2 to = waypoint - run.car->position;
        if (to.length() < 35) return;
        const real_t error = std::remainder(std::atan2(to.y, to.x) - run.car->rotation,
                                            2 * std::numbers::pi_v<real_t>);
        const real_t approach = std::min(top_speed, 115 + to.length() * 0.53f);
        const real_t desired = std::clamp(approach - std::abs(error) * 200, 43.0f, top_speed);
        const real_t adjust = std::clamp((desired - run.car->velocity.length()) / 22, -1.0f, 1.0f);
        set_stick_axes(input, {std::clamp(error * 2.2f, -1.0f, 1.0f), -adjust});
        run.step();
    }
    std::printf("could not drive to (%.1f, %.1f) from (%.1f, %.1f)\n",
                waypoint.x, waypoint.y, run.car->position.x, run.car->position.y);
    CHECK(false);
}

void walk_to(EscapeTest& run, Vec2 waypoint) {
    for (int i = 0; i < 150; ++i) {
        const Vec2 to = waypoint - run.driver->position;
        if (to.length() < 4) return;
        const real_t error = std::remainder(std::atan2(to.y, to.x) - run.driver->rotation,
                                            2 * std::numbers::pi_v<real_t>);
        set_stick_axes(run.tree.input(), {std::clamp(error * 10, -1.0f, 1.0f),
                                          std::abs(error) < 0.1f ? -1.0f : 0.0f});
        run.step();
    }
    CHECK(false);
}

int cue_count(const SceneTree& tree, std::string_view filename) {
    int count = 0;
    for (const auto& cmd : tree.audio().pending_music()) {
        if (cmd.path.ends_with(filename)) ++count;
    }
    for (const auto& shot : tree.audio().pending()) {
        if (shot.path.ends_with(filename)) ++count;
    }
    return count;
}

void test_driver_controls(const char* path) {
    EscapeTest run;
    if (!run.load(path)) return;
    CHECK(run.cruiser->set("top_speed", Value::of(0)));
    run.steal_car();
    Input& input = run.tree.input();
    input.press("move_left");
    run.interact();
    CHECK(run.get_controlled_body() == run.driver);
    const Vec2 start = run.driver->position;
    run.step(6);
    CHECK(run.driver->rotation == run.car->rotation);
    input.release("move_left");
    run.step();

    // Pivot away from the car without taking a step.
    input.press("move_left");
    run.step(18);
    input.release("move_left");
    CHECK(run.driver->position == start);
    CHECK(std::abs(run.driver->rotation + std::numbers::pi_v<real_t> / 2) < 0.01f);
    CHECK(cue_count(run.tree, "step-a.wav") == 0);
    input.press("accelerate");
    run.step(12);
    input.release("accelerate");
    const Vec2 forward = run.driver->position;
    CHECK(forward.y < start.y - 20);
    run.step();
    CHECK(run.driver->position == forward && run.driver->velocity == Vec2{});
    input.press("brake");
    run.step(12);
    input.release("brake");
    CHECK((run.driver->position - start).length() < 0.1f);
    input.press("move_right");
    run.step(18);
    input.release("move_right");
    input.press("move_up");
    run.step(8);
    input.release("move_up");
    CHECK(run.driver->position.x > start.x + 14);
    input.press("move_down");
    run.step(8);
    CHECK((run.driver->position - start).length() < 0.1f);
}

void test_jet_boarding_range(const char* path) {
    EscapeTest run;
    if (!run.load(path)) return;
    run.driver->position = run.jet->get_cockpit_position() + Vec2{-35, 0};
    run.interact();
    CHECK(run.get_controlled_body() == run.driver);
    run.steal_car();
    run.interact();
    CHECK(run.get_controlled_body() == run.driver);
    const Vec2 cockpit = run.jet->get_cockpit_position();
    run.driver->position = cockpit + Vec2{-46, 0};
    run.interact();
    CHECK(run.get_controlled_body() == run.driver);
    run.driver->position = cockpit + Vec2{-45, 0};
    run.interact();
    CHECK(run.get_controlled_body() == run.jet);
}

void test_full_escape(const char* path) {
    EscapeTest run;
    if (!run.load(path)) return;
    const Vec2 spawn = run.driver->position;
    Input& input = run.tree.input();
    walk_to(run, {300, 1707});
    walk_to(run, run.car->position + Vec2{0, -29});
    set_stick_axes(input, {});
    run.interact();
    CHECK(run.get_controlled_body() == run.car);
    if (run.get_controlled_body() != run.car) return;
    for (const Vec2 waypoint : {Vec2{3335, 1710}, Vec2{3420, 1620}, Vec2{3420, 1270},
                               Vec2{3524, 1190}, Vec2{6015, 1190}, Vec2{6100, 1100},
                               Vec2{6150, 890}, Vec2{6270, 823}}) {
        drive_to(run, waypoint, 320);
    }
    set_stick_axes(input, {0, 1});
    for (int i = 0; i < 60 && run.car->velocity.length() > 26; ++i) run.step();
    set_stick_axes(input, {});
    CHECK(run.car->position.x > 5700);
    CHECK(run.pursuit->has_base_response());
    CHECK(!run.pursuit->is_caught());
    run.interact();
    CHECK(run.get_controlled_body() == run.driver);
    if (run.get_controlled_body() != run.driver) return;
    run.interact();
    CHECK(run.get_controlled_body() == run.car);
    run.interact();
    CHECK(run.get_controlled_body() == run.driver);

    const Vec2 cockpit = run.jet->get_cockpit_position();
    walk_to(run, cockpit + Vec2{-52, 0});
    walk_to(run, cockpit + Vec2{-20, 0});
    set_stick_axes(input, {});
    auto* blocker = run.add_wall(cockpit + Vec2{-8, 0});
    CHECK(blocker->set("size", Value::of(Vec2{4, 56})));
    run.interact();
    CHECK(run.get_controlled_body() == run.driver);
    blocker->queue_free();
    run.step();

    // Hold walking/accelerate through entry; the jet must stay parked.
    input.press("move_up");
    run.interact();
    CHECK(run.get_controlled_body() == run.jet);
    if (run.get_controlled_body() != run.jet) return;
    CHECK(!run.driver->visible && run.driver->collision_layer == 0);
    run.step(36);
    CHECK(run.jet->get_speed() == 0);
    set_stick_axes(input, {});
    run.step();
    fly_from_apron(run.tree, *run.jet, 6980);
    CHECK(run.pursuit->get_alert() == WheelsUpPursuit::Alert::Clear);
    CHECK(cue_count(run.tree, "police-siren.wav") >= 1);
    for (const char* cue : {"title.wav", "chase.wav", "gate-crash.wav", "base.wav",
                            "mp-siren.wav", "base-alarm.wav", "canopy.wav", "spool.wav", "flight.wav", "escaped.wav"}) {
        CHECK(cue_count(run.tree, cue) == 1);
    }
    CHECK(cue_count(run.tree, "door.wav") == 4);
    CHECK(cue_count(run.tree, "step-a.wav") > 0);
    CHECK(cue_count(run.tree, "step-b.wav") > 0);
    CHECK(cue_count(run.tree, "burner.wav") > 0);
    CHECK(cue_count(run.tree, "cruise.wav") == 1);
    CHECK(cue_count(run.tree, "caught.wav") == 0);

    input.press("restart");
    run.tree.advance(run.tree.get_physics_delta());
    Node* driver = run.tree.get_current_scene()->get_node("Driver");
    CHECK(run.get_controlled_body() == driver);
    CHECK(driver && driver->as_node2d()->position == spawn);
}

void test_city_routes(const char* path) {
    // Turn north early and use the top road. Then try a southern loop
    // with a westbound leg before heading to the gate.
    for (bool south : {false, true}) {
        EscapeTest run;
        if (!run.load(path)) return;
        run.steal_car();
        if (south) {
            for (Vec2 p : {Vec2{1255, 1710}, Vec2{1340, 1800}, Vec2{1340, 2145},
                           Vec2{1250, 2230}, Vec2{905, 2230}, Vec2{820, 2140},
                           Vec2{820, 1275}, Vec2{910, 1190}}) drive_to(run, p);
        } else {
            for (Vec2 p : {Vec2{735, 1710}, Vec2{820, 1620}, Vec2{820, 755},
                           Vec2{910, 670}, Vec2{2815, 670}, Vec2{2900, 760},
                           Vec2{2900, 1105}, Vec2{2990, 1190}}) drive_to(run, p);
        }
        drive_to(run, {5800, 1190});
        CHECK(run.pursuit->has_base_response());
    }
}

void test_reinforcements(const char* path) {
    EscapeTest run;
    if (!run.load(path)) return;
    auto* scene = run.tree.get_current_scene();
    auto* backup = scene->get_node("Backup")->as_node2d();
    auto* interceptor = scene->get_node("Interceptor")->as_node2d();
    const Vec2 parked = interceptor->position;
    const Vec2 standby = backup->position;
    const auto dt = static_cast<real_t>(run.tree.get_physics_delta());
    auto chase = [&](Vec2 target) {
        run.pursuit->step_pursuit(target, 160, WheelsUpMode::Car, false, dt);
    };
    chase({900, 1710});
    CHECK(run.pursuit->cruiser_count() == 1);
    CHECK(backup->position == standby);
    for (int i = 0; i < 300 && !run.pursuit->warning(); ++i)
        chase({900 + 160 * dt * i, 1710});
    CHECK(run.pursuit->warning() != nullptr);
    CHECK(run.pursuit->cruiser_count() == 2);
    CHECK(backup->position == standby && interceptor->position == parked);
    // Turn away during the warning. The crossing car must finish its move.
    for (int i = 0; i < 120; ++i) chase({1340, 1710 - 160 * dt * i});
    CHECK(backup->position.y > 1710);
    CHECK(std::abs(backup->position.x - standby.x) < 5);
    for (int i = 0; i < 60; ++i) chase({2950, 1190});
    for (int i = 0; i < 300 && !run.pursuit->warning(); ++i)
        chase({3000 + 160 * dt * i, 1190});
    CHECK(run.pursuit->cruiser_count() == 3);
    CHECK(run.pursuit->warning() != nullptr);
    CHECK(interceptor->position == parked);
    for (int i = 0; i < 95; ++i) chase({3500, 1190});
    CHECK(interceptor->position.y < parked.y - 100);
    // The city reserves stay outside while the base responds to the alarm.
    const Vec2 standby_jeep = run.jeep->position;
    for (int i = 0; i < 120; ++i) {
        const Vec2 car{5680 + 160 * dt * i, 1190};
        chase(car);
        CHECK(run.jeep->position == standby_jeep);
        CHECK(backup->position.x < 5700 && interceptor->position.x < 5700);
    }
    CHECK(run.pursuit->has_base_response());
    CHECK(!run.pursuit->is_caught());
}

void test_pursuit_zones(const char* path) {
    EscapeTest run;
    if (!run.load(path)) return;
    using Alert = WheelsUpPursuit::Alert;
    const Vec2 parked_jeep = run.jeep->position;
    const Vec2 start_cruiser = run.cruiser->position;
    run.step(600);
    CHECK(run.pursuit->get_alert() == Alert::Ready);
    CHECK(run.pursuit->get_capture_fraction() == 0);
    CHECK(run.cruiser->position == start_cruiser);
    run.steal_car();
    run.tree.input().press("move_up");
    run.step(20);
    run.tree.input().release("move_up");
    CHECK(run.cruiser->position == start_cruiser);
    run.step(20);
    CHECK(run.cruiser->position.x > start_cruiser.x);
    CHECK(run.jeep->position == parked_jeep);
    CHECK(run.pursuit->get_alert() == Alert::City);
    CHECK(!run.pursuit->has_base_response());

    const auto tick = static_cast<real_t>(run.tree.get_physics_delta());
    run.pursuit->step_pursuit({5679, 1190}, 110, WheelsUpMode::Car, false, tick);
    CHECK(!run.pursuit->has_base_response());
    run.pursuit->step_pursuit({5680, 1203}, 110, WheelsUpMode::Car, false, tick);
    CHECK(run.pursuit->has_base_response());
    CHECK(run.pursuit->impact_y() == 13);
    CHECK(cue_count(run.tree, "gate-crash.wav") == 1);

    // Put the car just across the gate and exercise NPC movement against a
    // fast target, so the test can wait at the jurisdiction line safely.
    run.car->position = {5710, 1190};
    run.pursuit->step_pursuit(run.car->position, 110, WheelsUpMode::Car, false, tick);
    CHECK(run.pursuit->get_alert() == Alert::Base);
    CHECK(run.pursuit->shows_base_alarm());
    CHECK(cue_count(run.tree, "gate-crash.wav") == 1);
    for (int i = 0; i < 2300; ++i) {
        run.pursuit->step_pursuit(run.car->position, 110, WheelsUpMode::Car, false, tick);
        CHECK(run.cruiser->position.x < 5700);
        CHECK(run.jeep->position.x > 5700);
    }
    CHECK(run.cruiser->position.x > 5630);
    CHECK(run.jeep->position.y < parked_jeep.y - 80);
    CHECK(!run.pursuit->shows_base_alarm());
    CHECK(cue_count(run.tree, "gate-crash.wav") == 1);

    const Vec2 jeep_at_gate = run.jeep->position;
    run.pursuit->step_pursuit({5660, 1190}, 110, WheelsUpMode::Car, false, tick);
    CHECK(run.pursuit->get_alert() == Alert::City);
    CHECK(run.jeep->position == jeep_at_gate && run.jeep->velocity == Vec2{});
    run.pursuit->step_pursuit(run.car->position, 110, WheelsUpMode::Car, false, tick);
    CHECK(run.pursuit->is_jeep_active());
    CHECK(cue_count(run.tree, "gate-crash.wav") == 1);
    run.pursuit->step_pursuit(run.car->position, 110, WheelsUpMode::Jet, true, tick);
    CHECK(run.pursuit->get_alert() == Alert::Clear);
    CHECK(run.cruiser->velocity == Vec2{} && run.jeep->velocity == Vec2{});
}

void test_jeep_follows_driver(const char* path) {
    EscapeTest run;
    if (!run.load(path)) return;
    run.steal_car();
    const Vec2 post = run.jeep->position;
    run.car->position = {5720, 1190};
    run.step();
    CHECK(run.pursuit->has_base_response());
    CHECK(cue_count(run.tree, "base-alarm.wav") == 1);
    run.interact();
    CHECK(run.get_controlled_body() == run.driver);
    if (run.get_controlled_body() != run.driver) return;

    // Away from the parked Bruiser and on the other side of the MP jeep.
    const Vec2 abandoned_car = run.car->position;
    run.driver->position = run.jeep->position + Vec2{88, 0};
    run.step(177);  // 179 ticks since the breach, including interact()
    CHECK(!run.pursuit->is_jeep_active());
    CHECK(run.jeep->position == post);
    CHECK(cue_count(run.tree, "mp-siren.wav") == 0);
    run.step();
    CHECK(run.pursuit->is_jeep_active());
    CHECK(cue_count(run.tree, "mp-siren.wav") == 1);
    for (int i = 0; i < 120 && run.pursuit->get_capture_fraction() == 0; ++i) run.step();
    CHECK(run.jeep->position.x > post.x);
    CHECK(run.pursuit->get_capture_fraction() > 0);
    run.step(238);
    CHECK(!run.pursuit->is_caught());
    run.step();
    CHECK(run.pursuit->is_caught());
    CHECK(run.car->position == abandoned_car);
}

void test_theft_starts_pursuit(const char* path) {
    EscapeTest run;
    if (!run.load(path)) return;
    const Vec2 cruiser = run.cruiser->position;
    const Vec2 car = run.car->position;
    CHECK(run.get_controlled_body() == run.driver && run.driver->visible);
    run.interact();
    CHECK(run.get_controlled_body() == run.driver);
    // Walk north, turn right and keep walking into the rear bumper.
    run.tree.input().press("move_up");
    run.step(42);
    run.tree.input().release("move_up");
    run.tree.input().press("move_right");
    run.step(18);
    run.tree.input().release("move_right");
    run.tree.input().press("move_up");
    run.step(70);
    CHECK(std::abs(run.driver->position.y - car.y) < 1);
    CHECK(run.cruiser->position == cruiser && run.car->position == car);
    CHECK(run.pursuit->get_alert() == WheelsUpPursuit::Alert::Ready);
    CHECK(cue_count(run.tree, "chase.wav") == 0);
    run.interact();
    CHECK(run.get_controlled_body() == run.car);
    CHECK(run.pursuit->get_alert() == WheelsUpPursuit::Alert::City);
    CHECK(cue_count(run.tree, "chase.wav") == 1);
    run.step(35);
    CHECK(run.car->position == car && run.cruiser->position != cruiser);
    run.tree.input().release("move_up");
    run.step();
    run.tree.input().press("move_up");
    run.step(6);
    CHECK(run.car->position.x > car.x);
}

void test_jeep_arrival(const char* path) {
    // The same alarm gives a player who drove farther more time to park.
    auto arrival = [path](Vec2 parked) {
        EscapeTest run;
        if (!run.load(path)) return 0;
        run.steal_car();
        run.car->position = {5720, 1190};
        run.step();
        run.car->position = parked;
        for (int tick = 1; tick <= 540; ++tick) {
            run.step();
            if (run.pursuit->get_capture_fraction() > 0) return tick;
        }
        CHECK(false);
        return 0;
    };
    const int gate = arrival({5720, 1190});
    const int apron = arrival({6280, 820});
    CHECK(gate > 180);
    CHECK(apron > gate + 60);
}

void test_capture_handoffs(const char* path) {
    EscapeTest run;
    if (!run.load(path)) return;
    // Maintain uninterrupted contact through each handoff to isolate
    // the meter from changes in distance to the jeep.
    const auto dt = static_cast<real_t>(run.tree.get_physics_delta());
    const Vec2 target = run.jeep->position;
    auto hold = [&](WheelsUpMode mode, int ticks) {
        for (int i = 0; i < ticks; ++i) run.pursuit->step_pursuit(target, 0, mode, false, dt);
    };
    run.pursuit->step_pursuit({5680, 1190}, 110, WheelsUpMode::Car, false, dt);
    hold(WheelsUpMode::Car, 179);
    CHECK(run.pursuit->get_capture_fraction() == 0);
    hold(WheelsUpMode::Car, 48);
    CHECK(std::abs(run.pursuit->get_capture_fraction() - 0.5f) < 0.001f);
    hold(WheelsUpMode::Foot, 60);
    CHECK(std::abs(run.pursuit->get_capture_fraction() - 0.25f) < 0.001f);
    hold(WheelsUpMode::Car, 24);
    hold(WheelsUpMode::Foot, 60);
    CHECK(std::abs(run.pursuit->get_capture_fraction() - 0.75f) < 0.001f);
    hold(WheelsUpMode::Jet, 60);
    CHECK(std::abs(run.pursuit->get_capture_fraction() - 0.2f) < 0.001f);
    hold(WheelsUpMode::Jet, 239);
    CHECK(!run.pursuit->is_caught());
    hold(WheelsUpMode::Jet, 1);
    CHECK(run.pursuit->is_caught());
}

void test_capture_retry(const char* path) {
    EscapeTest run;
    if (!run.load(path)) return;
    const Vec2 spawn = run.driver->position;
    run.steal_car();
    for (int i = 0; i < 180 && run.pursuit->get_capture_fraction() == 0; ++i) run.step();
    CHECK(run.pursuit->get_capture_fraction() > 0);
    CHECK(!run.pursuit->is_caught());
    // Brief contact is recoverable; distance clears the meter.
    run.step(25);
    CHECK(!run.pursuit->is_caught());
    run.car->position.x += 95;
    run.step();
    CHECK(run.pursuit->get_capture_fraction() == 0);
    for (int i = 0; i < 240 && !run.pursuit->is_caught(); ++i) run.step();
    CHECK(run.pursuit->is_caught());
    const Vec2 caught_at = run.car->position;
    run.tree.input().press("move_up");
    run.step(20);
    CHECK(run.car->position == caught_at);
    CHECK(cue_count(run.tree, "caught.wav") == 1);
    run.tree.input().release("move_up");
    run.tree.input().press("restart");
    run.tree.advance(run.tree.get_physics_delta());
    Node* root = run.tree.get_current_scene();
    auto* pursuit = static_cast<WheelsUpPursuit*>(root->get_node("Pursuit"));
    CHECK(pursuit && pursuit->get_alert() == WheelsUpPursuit::Alert::Ready && !pursuit->has_base_response());
    Node* player = run.get_controlled_body();
    CHECK(player && player->as_node2d()->position == spawn);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    test_takeoff_conditions(argv[1]);
    test_obstacle_clearance(argv[1]);
    test_escape_from_apron(argv[1]);
    test_exit_rules(argv[2]);
    test_driver_controls(argv[2]);
    test_jet_boarding_range(argv[2]);
    test_full_escape(argv[2]);
    test_city_routes(argv[2]);
    test_reinforcements(argv[2]);
    test_pursuit_zones(argv[2]);
    test_jeep_follows_driver(argv[2]);
    test_theft_starts_pursuit(argv[2]);
    test_jeep_arrival(argv[2]);
    test_capture_handoffs(argv[2]);
    test_capture_retry(argv[2]);
    if (failures == 0) std::puts("Wheels Up tests passed");
    return failures == 0 ? 0 : 1;
}

#include <cmath>
#include <cstdio>

#include "engine/input.h"
#include "engine/scene_file.h"
#include "engine/scene_tree.h"
#include "game/scenes.h"
#include "games/wheels_up/flight.h"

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

void test_escape_from_apron(const char* path) {
    FlightTest flight;
    if (!flight.load(path)) return;
    Input& input = flight.tree.input();
    const Vec2 spawn = flight.jet->position;
    CHECK(flight.jet->get_phase() == Phase::Taxi);

    // Taxi up to runway 09 and brake so the turn stays in the takeoff lane.
    input.press("move_up");
    for (int i = 0; i < 300 && flight.jet->position.y > 460; ++i) flight.step();
    CHECK(flight.jet->position.y <= 460);
    input.release("move_up");
    input.press("move_down");
    flight.step(40);
    CHECK(flight.jet->get_speed() == 0);
    input.release("move_down");
    input.press("accelerate");
    input.gamepad().connected = true;
    input.gamepad().left_stick.x = 1;
    for (int i = 0; i < 90 && flight.jet->get_heading() < -0.04f; ++i) flight.step();
    input.gamepad().left_stick.x = 0;
    CHECK(std::abs(flight.jet->get_heading()) < 0.1f);
    CHECK(flight.jet->is_lined_up());

    // Lift off, bank right, then head west over the town marker.
    for (int i = 0; i < 250 && flight.jet->position.x < 1100; ++i) flight.step();
    CHECK(flight.jet->get_phase() == Phase::Flying);
    CHECK(flight.jet->has_ground_clearance());
    input.press("move_right");
    for (int i = 0; i < 210 && std::abs(flight.jet->get_heading()) < 3.10f; ++i) flight.step();
    input.release("move_right");
    input.release("accelerate");
    // A wide turn brings the jet south, then west.
    for (int i = 0; i < 160 && flight.jet->get_phase() == Phase::Flying; ++i) flight.step();
    CHECK(flight.jet->get_phase() == Phase::Finished);
    const Vec2 finish = flight.jet->position;
    flight.step(40);
    CHECK(flight.jet->position == finish);
    input.press("restart");
    flight.step();
    CHECK(flight.jet->get_phase() == Phase::Taxi);
    CHECK(flight.jet->position == spawn);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    test_takeoff_conditions(argv[1]);
    test_obstacle_clearance(argv[1]);
    test_escape_from_apron(argv[1]);
    if (failures == 0) std::puts("Wheels Up flight tests passed");
    return failures == 0 ? 0 : 1;
}

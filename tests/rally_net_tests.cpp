// Networked Time to Spare stage over virtual connections with uneven
// latency: the loading gate and its deadline, a two-by-two grid, the
// countdown and a launch exactly on the GO tick, host-resolved contact that
// every driver ends up agreeing with, unranked late arrivals and mid-stage
// joins, and stale commands from a previous occupant.

#include <cmath>
#include <cstdio>
#include <deque>
#include <memory>
#include <string>
#include <vector>

#include "engine/net/virtual_connection.h"
#include "engine/scene_file.h"
#include "engine/scene_tree.h"
#include "engine/state_buffer.h"
#include "game/common.h"
#include "game/rally_net.h"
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

// Holds every message for a number of client ticks in each direction.
class DelayedConnection final : public Connection {
public:
    DelayedConnection(std::unique_ptr<Connection> inner, uint64_t delay_ticks)
        : inner_(std::move(inner)), delay_(delay_ticks) {}

    void step() { ++tick_; }
    State get_state() const override { return inner_ ? inner_->get_state() : State::Closed; }

    bool send(std::string_view message, Delivery delivery) override {
        if (!inner_ || inner_->get_state() == State::Closed) return false;
        outbound_.push_back({tick_ + delay_, delivery, std::string(message)});
        return true;
    }

    void poll(std::vector<std::string>* incoming) override {
        if (!inner_) return;
        while (!outbound_.empty() && outbound_.front().deliver_at <= tick_) {
            inner_->send(outbound_.front().payload, outbound_.front().delivery);
            outbound_.pop_front();
        }
        std::vector<std::string> raw;
        inner_->poll(&raw);
        for (std::string& msg : raw) inbound_.push_back({tick_ + delay_, Delivery::Reliable, std::move(msg)});
        while (!inbound_.empty() && inbound_.front().deliver_at <= tick_) {
            if (incoming) incoming->push_back(std::move(inbound_.front().payload));
            inbound_.pop_front();
        }
    }

    void close() override {
        if (inner_) inner_->close();
    }

private:
    struct Queued {
        uint64_t deliver_at = 0;
        Delivery delivery = Delivery::Reliable;
        std::string payload;
    };
    std::unique_ptr<Connection> inner_;
    uint64_t delay_ = 0;
    uint64_t tick_ = 0;
    std::deque<Queued> outbound_;
    std::deque<Queued> inbound_;
};

NodeRegistry make_registry() {
    NodeRegistry registry;
    register_engine_types(registry);
    register_common_types(registry);
    register_time_to_spare_types(registry);
    return registry;
}

struct Driver {
    std::unique_ptr<SceneTree> tree;
    std::unique_ptr<RallyClient> client;
    DelayedConnection* conn = nullptr;
    int slot = 0;
    bool steering = false;
};

struct Rally {
    explicit Rally(const NodeRegistry& reg) : registry(reg) {
        host_tree.registry = &registry;
        host_tree.res_root = ".";
    }

    bool start(int slots) { return server.start(host_tree, slots); }

    Driver& join(int slot, uint64_t delay) {
        auto pair = create_virtual_connection_pair();
        server.add_client(slot, std::move(pair.a));
        auto delayed = std::make_unique<DelayedConnection>(std::move(pair.b), delay);
        Driver driver;
        driver.slot = slot;
        driver.conn = delayed.get();
        driver.tree = std::make_unique<SceneTree>();
        driver.tree->registry = &registry;
        driver.tree->res_root = ".";
        SceneError error;
        if (!driver.tree->change_scene_now("res://scenes/time_to_spare.scene", &error)) {
            std::printf("scene error: %s\n", error.to_string().c_str());
        }
        driver.client = std::make_unique<RallyClient>(std::move(delayed));
        drivers.push_back(std::move(driver));
        return drivers.back();
    }

    // Steers a driver's local car towards the road ahead with the throttle down.
    static void steer(Driver& driver) {
        SceneTree& tree = *driver.tree;
        const RallyCourse* course = find_rally_course(&tree);
        const RallyStage* stage = find_rally_stage(&tree);
        const RallyCar* car = stage ? stage->get_local_car() : nullptr;
        tree.input().set_action_strength("accelerate", 1.0f);
        if (!course || !car) return;
        const real_t lookahead = std::min(course->get_length(), car->get_course_distance() + 85.0f);
        const Vec2 to_target = course->sample_distance(lookahead).position - car->position;
        real_t diff = std::fmod(std::atan2(to_target.y, to_target.x) - car->get_heading() + 3.14159265f, 6.2831853f);
        if (diff < 0) diff += 6.2831853f;
        diff -= 3.14159265f;
        tree.input().set_action_strength("move_left", diff < -0.06f ? 1.0f : 0.0f);
        tree.input().set_action_strength("move_right", diff > 0.06f ? 1.0f : 0.0f);
    }

    void tick() {
        server.step_tick();
        for (Driver& driver : drivers) {
            if (driver.steering) steer(driver);
            driver.conn->step();
            driver.client->advance_tick(*driver.tree);
        }
    }

    const NodeRegistry& registry;
    SceneTree host_tree;
    RallyServer server;
    std::deque<Driver> drivers;
};

real_t min_contact_distance(RallyServer& server) {
    real_t closest = 1e9f;
    std::vector<RallyCar*> cars;
    for (Node* node : server.world().get_nodes_in_group("rally_car")) {
        auto* car = static_cast<RallyCar*>(node);
        if (car->has_contact()) cars.push_back(car);
    }
    for (size_t i = 0; i < cars.size(); ++i) {
        for (size_t j = i + 1; j < cars.size(); ++j) {
            closest = std::min(closest, (cars[i]->position - cars[j]->position).length());
        }
    }
    return closest;
}

void test_four_drivers_one_stage() {
    const NodeRegistry reg = make_registry();
    Rally rally(reg);
    CHECK(rally.start(4));
    const uint64_t delays[4] = {0, 1, 3, 5};
    for (int slot = 0; slot < 4; ++slot) {
        Driver& driver = rally.join(slot, delays[slot]);
        driver.tree->input().press("accelerate");  // drivers may hold throttle through the countdown
    }

    // Every starter loads within a few ticks, so the grid does not wait for the deadline.
    for (int i = 0; i < 60 && rally.server.get_go_tick() == 0; ++i) rally.tick();
    const uint64_t go = rally.server.get_go_tick();
    CHECK(go != 0 && go < kRallyLoadDeadline);
    RallyStage* host = rally.server.stage();
    SceneTree& world = rally.server.world();
    for (int slot = 0; slot < 4; ++slot) {
        CHECK(host->get_driver(slot)->present && host->get_driver(slot)->ranked);
        CHECK(find_rally_car(&world, slot)->has_contact());
    }
    // Two rows of two, side by side and clear of each other.
    CHECK(min_contact_distance(rally.server) > 28.0f);

    Vec2 grid[4];
    for (int slot = 0; slot < 4; ++slot) grid[slot] = find_rally_car(&world, slot)->position;
    bool held = true;
    bool counted_down = true;
    int cues_seen = 0;
    while (rally.server.get_tick() < go) {
        rally.tick();
        for (int slot = 0; slot < 4; ++slot) {
            const RallyCar* car = find_rally_car(&world, slot);
            held = held && car->position.x == grid[slot].x && car->position.y == grid[slot].y &&
                   host->get_driver(slot)->time_remaining == host->get_time_limit();
        }
        // Each driver sees 3, 2 and 1 a second apart, from its estimate of the host's tick.
        for (Driver& driver : rally.drivers) {
            const uint64_t estimate = driver.client->get_estimated_server_tick();
            const std::string& banner = find_match(driver.tree.get())->banner();
            const char* expected = nullptr;
            if (estimate >= go - 180 + 2 && estimate < go - 120) expected = "3";
            if (estimate >= go - 120 + 2 && estimate < go - 60) expected = "2";
            if (estimate >= go - 60 + 2 && estimate < go - 1) expected = "1";
            if (expected) {
                ++cues_seen;
                counted_down = counted_down && banner == expected;
            }
        }
    }
    // No motion or clock loss through GO - 1, then every car launches on GO.
    CHECK(held);
    CHECK(counted_down);
    CHECK(cues_seen > 4 * 150);
    CHECK(rally.server.get_tick() == go);
    rally.tick();
    for (int slot = 0; slot < 4; ++slot) {
        CHECK(find_rally_car(&world, slot)->get_speed() > 0.0f);
        CHECK(host->get_driver(slot)->time_remaining < host->get_time_limit());
    }

    // Everyone steers for the road ahead, so the grid squeezes together.
    for (Driver& driver : rally.drivers) driver.steering = true;
    real_t closest = 1e9f;
    for (int i = 0; i < 360; ++i) {
        rally.tick();
        closest = std::min(closest, min_contact_distance(rally.server));
    }
    std::printf("rally net: closest approach %.2f\n", static_cast<double>(closest));
    // Cars touched, and the host never let them overlap.
    CHECK(closest < 29.0f);
    CHECK(closest > 27.0f);

    // Lift off and coast to a stop: every driver ends up agreeing with the host.
    for (Driver& driver : rally.drivers) {
        driver.steering = false;
        driver.tree->input().release_all();
    }
    for (int i = 0; i < 600; ++i) rally.tick();
    real_t worst = 0;
    for (Driver& driver : rally.drivers) {
        CHECK(driver.client->get_corrections() > 0);
        for (int slot = 0; slot < 4; ++slot) {
            const RallyCar* seen = find_rally_car(driver.tree.get(), slot);
            const RallyCar* truth = find_rally_car(&world, slot);
            CHECK(seen != nullptr);
            if (seen) worst = std::max(worst, (seen->position - truth->position).length());
        }
        const RallyStage* view = find_rally_stage(driver.tree.get());
        // The view trails the host by the network delay.
        CHECK(std::fabs(view->get_time_remaining() - host->get_driver(driver.slot)->time_remaining) < 0.2f);
        CHECK(view->get_checkpoints_crossed() == host->get_driver(driver.slot)->checkpoints_crossed);
    }
    std::printf("rally net: worst disagreement %.3f\n", static_cast<double>(worst));
    CHECK(worst < 2.0f);
    CHECK(rally.server.get_stale_commands() == 0);
}

void test_late_loading_and_mid_stage_join() {
    const NodeRegistry reg = make_registry();
    Rally rally(reg);
    CHECK(rally.start(4));
    const uint64_t delays[3] = {0, 2, 4};
    for (int slot = 0; slot < 3; ++slot) {
        Driver& driver = rally.join(slot, delays[slot]);
        driver.tree->input().press("accelerate");
    }
    // Slot 2 is a slow device that has not loaded by the deadline.
    rally.drivers[2].client->hold_loading(true);
    for (int i = 0; i < static_cast<int>(kRallyLoadDeadline) + 10 && rally.server.get_go_tick() == 0; ++i) {
        rally.tick();
    }
    const uint64_t go = rally.server.get_go_tick();
    RallyStage* host = rally.server.stage();
    SceneTree& world = rally.server.world();
    CHECK(go >= kRallyLoadDeadline);
    CHECK(host->get_driver(0)->present && host->get_driver(1)->present);
    CHECK(!host->get_driver(2)->present);

    while (rally.server.get_tick() < go + 60) rally.tick();
    CHECK(find_rally_car(&world, 0)->get_speed() > 0.0f);
    // No car for the slow device until it loads.
    CHECK(find_rally_car(&world, 2) == nullptr || !find_rally_car(&world, 2)->visible);

    // The slow device loads after GO: it drives at once, unranked.
    rally.drivers[2].client->hold_loading(false);
    for (int i = 0; i < 20 && !host->get_driver(2)->present; ++i) rally.tick();
    CHECK(host->get_driver(2)->present && !host->get_driver(2)->ranked);
    CHECK(!find_rally_car(&world, 2)->has_contact());
    for (int i = 0; i < 30; ++i) rally.tick();
    CHECK(find_rally_car(&world, 2)->get_speed() > 0.0f);
    CHECK(host->get_driver(2)->time_remaining < host->get_time_limit());

    // A fourth member joins mid-stage and drives straight away, unranked.
    Driver& late = rally.join(3, 3);
    late.tree->input().press("accelerate");
    for (int i = 0; i < 30 && !host->get_driver(3)->present; ++i) rally.tick();
    CHECK(host->get_driver(3)->present && !host->get_driver(3)->ranked);
    for (int i = 0; i < 30; ++i) rally.tick();
    CHECK(find_rally_car(&world, 3)->get_speed() > 0.0f);
    const RallyStage* late_view = find_rally_stage(late.tree.get());
    CHECK(late_view->get_net_role() == RallyStage::NetRole::Client && late_view->get_local_slot() == 3);
    CHECK(!late_view->local().ranked);
    CHECK(host->get_driver(0)->ranked && host->get_driver(1)->ranked);

    // Commands stamped for a previous occupant of a slot are ignored.
    auto pair = create_virtual_connection_pair();
    rally.server.add_client(1, std::move(pair.a));
    StateBuffer stale;
    stale.put(static_cast<uint8_t>(2));  // input
    stale.put(static_cast<uint32_t>(2));  // slot 1's first occupant
    stale.put(rally.server.get_tick() + 2);
    stale.put(1.0f);
    stale.put(1.0f);
    stale.put(0.0f);
    stale.put(static_cast<uint8_t>(0));
    pair.b->send(stale.as_string_view(), Delivery::Reliable);
    for (int i = 0; i < 4; ++i) rally.server.step_tick();
    CHECK(rally.server.get_stale_commands() == 1);
}

}  // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    test_four_drivers_one_stage();
    test_late_loading_and_mid_stage_join();
    if (g_failures > 0) {
        std::printf("%d failures\n", g_failures);
        return 1;
    }
    std::printf("all rally net tests passed\n");
    return 0;
}

// Networked Time to Spare stage over virtual connections with uneven
// latency: the loading gate and its deadline, a two-by-two grid, the
// countdown and a launch exactly on the GO tick, host-resolved contact that
// every driver ends up agreeing with, unranked late arrivals and mid-stage
// joins, and stale commands from a previous occupant. Then a full rally:
// eight stages with Service Park purchases and deadlines, a reconnect that
// keeps its result, a tie in the standings and no solo score saved. And
// through a real room: leaving a rally and coming back.

#include <chrono>
#include <cmath>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "engine/net/virtual_connection.h"
#include "engine/online/credential.h"
#include "engine/online/local_ip.h"
#include "engine/online/online_account.h"
#include "engine/online/server_session.h"
#include "engine/save_data.h"
#include "engine/scene_file.h"
#include "engine/scene_tree.h"
#include "engine/state_buffer.h"
#include "game/common.h"
#include "game/rally_net.h"
#include "game/scenes.h"
#include "games/time_to_spare/time_to_spare.h"
#include "tests/room_rig.h"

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
    void set_delay(uint64_t ticks) { delay_ = ticks; }
    // About half the messages arrive a tick later, still in order: two
    // devices' ticks never line up exactly.
    void set_uneven(bool uneven) { uneven_ = uneven; }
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
        for (std::string& msg : raw) {
            random_ = random_ * 1664525u + 1013904223u;
            uint64_t at = tick_ + delay_ + (uneven_ ? (random_ >> 16) % 2 : 0);
            if (!inbound_.empty()) at = std::max(at, inbound_.back().deliver_at);
            inbound_.push_back({at, Delivery::Reliable, std::move(msg)});
        }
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
    bool uneven_ = false;
    uint32_t random_ = 7;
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

// Where a car is drawn.
Vec2 drawn_position(const RallyCar& car) { return car.get_draw_transform().origin; }

struct Driver {
    std::unique_ptr<SceneTree> tree;
    std::unique_ptr<RallyClient> client;
    DelayedConnection* conn = nullptr;
    int slot = 0;
    bool steering = false;
    bool erratic = false;  // brakes and swerves at random
    uint32_t random = 1;
    int stunt = 0;
    int stunt_ticks = 0;
};

struct Rally {
    explicit Rally(const NodeRegistry& reg) : registry(reg) {
        host_tree.registry = &registry;
        host_tree.res_root = ".";
    }

    bool start(int slots) { return server.start(host_tree, slots); }

    Driver& join(int slot, uint64_t delay, SaveData* saves = nullptr) {
        auto pair = create_virtual_connection_pair();
        server.set_member(slot, "member-" + std::to_string(slot));
        server.add_client(slot, std::move(pair.a));
        auto delayed = std::make_unique<DelayedConnection>(std::move(pair.b), delay);
        Driver driver;
        driver.slot = slot;
        driver.conn = delayed.get();
        driver.tree = std::make_unique<SceneTree>();
        driver.tree->registry = &registry;
        driver.tree->res_root = ".";
        driver.tree->saves = saves;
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

    // Now and then brakes hard, swerves or pulls the handbrake: the controls
    // hardest for the others to guess.
    static void swerve(Driver& driver) {
        Input& input = driver.tree->input();
        driver.random = driver.random * 1664525u + 1013904223u;
        if (driver.stunt_ticks > 0) {
            --driver.stunt_ticks;
        } else {
            driver.stunt = (driver.random >> 16) % 30 == 0 ? 1 + static_cast<int>((driver.random >> 21) % 4) : 0;
            driver.stunt_ticks = driver.stunt != 0 ? 6 + static_cast<int>((driver.random >> 24) % 12) : 0;
        }
        input.set_action_strength("brake", driver.stunt == 1 ? 1.0f : 0.0f);
        input.set_action_strength("handbrake", driver.stunt == 2 ? 1.0f : 0.0f);
        if (driver.stunt == 1) input.set_action_strength("accelerate", 0.0f);
        if (driver.stunt >= 3) {
            input.set_action_strength("move_left", driver.stunt == 3 ? 1.0f : 0.0f);
            input.set_action_strength("move_right", driver.stunt == 4 ? 1.0f : 0.0f);
        }
    }

    void tick() {
        server.step_tick();
        for (Driver& driver : drivers) {
            if (driver.steering) steer(driver);
            if (driver.erratic) swerve(driver);
            driver.conn->step();
            const auto start = std::chrono::steady_clock::now();
            driver.client->advance_tick(*driver.tree);
            const std::chrono::duration<double, std::micro> took = std::chrono::steady_clock::now() - start;
            client_us += took.count();
            ++client_ticks;
        }
    }

    double client_us = 0;
    int client_ticks = 0;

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
    bool stayed_on_grid = true;
    int launched_on_go = 0;
    bool seen_go[4] = {};
    while (rally.server.get_tick() < go) {
        rally.tick();
        for (int slot = 0; slot < 4; ++slot) {
            const RallyCar* car = find_rally_car(&world, slot);
            held = held && car->position.x == grid[slot].x && car->position.y == grid[slot].y &&
                   host->get_driver(slot)->time_remaining == host->get_time_limit();
        }
        // Each driver sees 3, 2 and 1 a second apart, on the clock their own car is shown at.
        for (Driver& driver : rally.drivers) {
            const uint64_t present = driver.client->get_present_tick();
            const std::string& banner = find_match(driver.tree.get())->banner();
            const char* expected = nullptr;
            if (present >= go - 180 && present < go - 120) expected = "3";
            if (present >= go - 120 && present < go - 60) expected = "2";
            if (present >= go - 60 && present < go) expected = "1";
            if (expected) {
                ++cues_seen;
                counted_down = counted_down && banner == expected;
            }
            // With the throttle held, the car they see waits for the GO they see.
            const RallyCar* shown = find_rally_car(driver.tree.get(), driver.slot);
            if (banner == "3" || banner == "2" || banner == "1") {
                stayed_on_grid = stayed_on_grid && shown && shown->position.x == grid[driver.slot].x &&
                                 shown->position.y == grid[driver.slot].y && shown->get_speed() == 0.0f;
            } else if (banner == "GO!" && !seen_go[driver.slot]) {
                seen_go[driver.slot] = true;
                if (shown && shown->get_speed() > 0.0f) ++launched_on_go;
            }
        }
    }
    // No motion or clock loss through GO - 1, then every car launches on GO.
    CHECK(held);
    CHECK(counted_down);
    CHECK(stayed_on_grid);
    CHECK(launched_on_go == 4);
    CHECK(cues_seen > 4 * 150);
    CHECK(rally.server.get_tick() == go);
    rally.tick();
    for (int slot = 0; slot < 4; ++slot) {
        CHECK(find_rally_car(&world, slot)->get_speed() > 0.0f);
        CHECK(host->get_driver(slot)->time_remaining < host->get_time_limit());
    }

    // Each driver runs just far enough ahead of the host for the commands to
    // arrive: the trip there and back, not a fixed lead. The first lead was
    // enough for all of them, so nothing has come late.
    CHECK(rally.server.get_late_commands() == 0);
    for (Driver& driver : rally.drivers) {
        const int ahead = static_cast<int>(driver.client->get_present_tick() - rally.server.get_tick());
        const int trip = static_cast<int>(delays[driver.slot]);
        std::printf("rally net: one-way delay %d, %d ticks ahead of the host\n", trip, ahead);
        CHECK(ahead >= trip && ahead <= trip + 3);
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
        CHECK(driver.client->get_rollback().get_rollbacks() > 0);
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

// The connection slows down in the middle of a stage, past what the first
// lead allowed for, then recovers.
void test_lead_follows_the_connection() {
    const NodeRegistry reg = make_registry();
    Rally rally(reg);
    CHECK(rally.start(2));
    for (int slot = 0; slot < 2; ++slot) rally.join(slot, slot).steering = true;
    for (int i = 0; i < 60 && rally.server.get_go_tick() == 0; ++i) rally.tick();
    const uint64_t go = rally.server.get_go_tick();
    while (rally.server.get_tick() < go + 60) rally.tick();
    Driver& driver = rally.drivers[1];
    const auto ahead = [&] {
        return static_cast<int>(driver.client->get_present_tick() - rally.server.get_tick());
    };
    const int near_lead = ahead();
    CHECK(near_lead <= 4 && rally.server.get_late_commands() == 0);

    driver.conn->set_delay(10);
    for (int i = 0; i < 90; ++i) rally.tick();
    const int late = rally.server.get_late_commands();
    std::printf("rally net: slower connection, %d ticks ahead, %d commands late\n", ahead(), late);
    CHECK(late > 0 && late < 40);
    CHECK(ahead() >= 10 && ahead() <= 14);
    for (int i = 0; i < 300; ++i) rally.tick();
    CHECK(rally.server.get_late_commands() == late);

    // Back to normal: eased off a tick at a time, with nothing late.
    driver.conn->set_delay(1);
    int most_moved = 0;
    uint64_t before = driver.client->get_present_tick();
    for (int i = 0; i < 900; ++i) {
        rally.tick();
        const uint64_t present = driver.client->get_present_tick();
        most_moved = std::max(most_moved, static_cast<int>(present - before));
        CHECK(present >= before);
        before = present;
    }
    CHECK(most_moved == 1);
    CHECK(ahead() <= near_lead + 1 && rally.server.get_late_commands() == late);
}

// What the drivers see over five seconds of four cars racing side by side.
struct Views {
    bool ok = false;
    // How far apart a car is on its driver's own screen and on another's.
    double gap_pixels = 0, gap_ticks = 0;
    // Share of ticks in which a car's drawn movement is off by more than half
    // a tick's travel at its speed, and the largest such error in pixels.
    double rival_uneven = 0, own_uneven = 0;
    double rival_worst = 0, own_worst = 0;
    double client_us = 0;  // mean time for one client tick
};

struct Race {
    const char* name;
    uint64_t delays[4];
    bool uneven = false;
    bool erratic = false;
};

Views watch_race(const Race& race) {
    Views views;
    const NodeRegistry reg = make_registry();
    Rally rally(reg);
    if (!rally.start(4)) return views;
    for (int slot = 0; slot < 4; ++slot) {
        Driver& driver = rally.join(slot, race.delays[slot]);
        driver.steering = true;
        driver.random = 7u + static_cast<uint32_t>(slot);
        // The host's own client is always in step with it.
        driver.conn->set_uneven(race.uneven && slot != 0);
    }
    for (int i = 0; i < 90 && rally.server.get_go_tick() == 0; ++i) rally.tick();
    const uint64_t go = rally.server.get_go_tick();
    if (go == 0) return views;
    while (rally.server.get_tick() < go + 120) rally.tick();
    for (Driver& driver : rally.drivers) driver.erratic = race.erratic;
    rally.client_us = 0;
    rally.client_ticks = 0;
    Vec2 before[4][4];
    int gaps = 0, rivals = 0, owns = 0;
    for (int i = 0; i < 300; ++i) {
        rally.tick();
        for (const Driver& viewer : rally.drivers) {
            for (int slot = 0; slot < 4; ++slot) {
                const RallyCar* car = find_rally_car(viewer.tree.get(), slot);
                const RallyCar* mine = find_rally_car(rally.drivers[static_cast<size_t>(slot)].tree.get(), slot);
                if (!car || !mine) return views;
                Vec2& last = before[viewer.slot][slot];
                const double travel = static_cast<double>(car->get_speed()) / 60;
                const double moved = static_cast<double>((drawn_position(*car) - last).length());
                last = drawn_position(*car);
                if (i == 0 || car->get_speed() < 100) continue;
                const double error = std::fabs(moved - travel);
                const bool own = slot == viewer.slot;
                (own ? owns : rivals) += 1;
                (own ? views.own_uneven : views.rival_uneven) += error > travel / 2;
                double& worst = own ? views.own_worst : views.rival_worst;
                worst = std::max(worst, error);
                if (own) continue;
                const double gap = static_cast<double>((drawn_position(*mine) - drawn_position(*car)).length());
                views.gap_pixels += gap;
                views.gap_ticks += gap / travel;
                ++gaps;
            }
        }
    }
    if (gaps < 1000 || owns < 300) return views;
    views.ok = true;
    views.client_us = rally.client_us / rally.client_ticks;
    views.gap_pixels /= gaps;
    views.gap_ticks /= gaps;
    views.rival_uneven *= 100.0 / rivals;
    views.own_uneven *= 100.0 / owns;
    return views;
}

// Measurements, not a test: rally_net_tests report
void print_views() {
    const Race races[] = {
        {"same PC", {0, 0, 0, 0}, true},          {"17 ms", {1, 1, 1, 1}, true},
        {"50 ms", {3, 3, 3, 3}, true},            {"100 ms", {6, 6, 6, 6}, true},
        {"150 ms", {9, 9, 9, 9}, true},           {"0 to 100 ms", {0, 1, 3, 6}, true},
        {"erratic, same PC", {0, 0, 0, 0}, true, true}, {"erratic, 17 ms", {1, 1, 1, 1}, true, true},
        {"erratic, 50 ms", {3, 3, 3, 3}, true, true},   {"erratic, 100 ms", {6, 6, 6, 6}, true, true},
        {"erratic, 150 ms", {9, 9, 9, 9}, true, true},  {"erratic, 0 to 100 ms", {0, 1, 3, 6}, true, true},
    };
    for (const Race& race : races) {
        const Views v = watch_race(race);
        std::printf("%-21s screens %5.1f px (%5.2f ticks) apart | rivals uneven %4.1f%%, worst %4.1f px | "
                    "own car uneven %4.1f%%, worst %4.1f px | %.0f us a tick%s\n",
                    race.name, v.gap_pixels, v.gap_ticks, v.rival_uneven, v.rival_worst, v.own_uneven, v.own_worst,
                    v.client_us, v.ok ? "" : " (too few samples)");
    }
}

// A driver's own screen and everyone else's show a car in nearly the same place.
void test_gap_between_screens() {
    for (const uint64_t delay : {0, 3}) {
        const Views views = watch_race({"even", {delay, delay, delay, delay}});
        CHECK(views.ok);
        std::printf("rally net: one-way delay %d, screens %.0f px (%.1f ticks) apart\n", static_cast<int>(delay),
                    views.gap_pixels, views.gap_ticks);
        CHECK(views.gap_ticks < 5 + 2 * static_cast<double>(delay));
    }
}

// Rivals move evenly although their snapshots don't arrive evenly.
void test_rivals_move_evenly() {
    const Views views = watch_race({"uneven", {1, 1, 1, 1}, true});
    CHECK(views.ok);
    std::printf("rally net: uneven arrivals, rivals moved unevenly in %.1f%% of ticks\n", views.rival_uneven);
    CHECK(views.rival_uneven < 1);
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

// Counts every save, which a networked rally must never make.
class CountingSaves : public SaveData {
public:
    mutable int reads = 0;
    int writes = 0;
    std::string read_text(std::string_view, size_t) const override {
        ++reads;
        return {};
    }
    bool write_text(std::string_view, std::string_view) override {
        ++writes;
        return true;
    }
    std::string get_local_date() const override { return "2026-12-20"; }
};

// One press and release, a tick each.
void tap(Rally& rally, Driver& driver, const char* action) {
    driver.tree->input().press(action);
    rally.tick();
    driver.tree->input().release(action);
    rally.tick();
}

Driver* driver_in(Rally& rally, int slot) {
    Driver* found = nullptr;
    for (Driver& driver : rally.drivers) {
        if (driver.slot == slot) found = &driver;  // the newest, after a reconnect
    }
    return found;
}

void test_eight_stage_rally() {
    const NodeRegistry reg = make_registry();
    Rally rally(reg);
    CountingSaves saves;
    rally.host_tree.saves = &saves;
    CHECK(rally.start(4));
    const uint64_t delays[3] = {0, 2, 4};
    for (int slot = 0; slot < 3; ++slot) rally.join(slot, delays[slot], &saves);
    rally.drivers[0].steering = true;
    rally.drivers[1].steering = true;  // slot 2 sits still and runs out of time
    RallyStage* host = rally.server.stage();
    SceneTree& world = rally.server.world();
    const RallyCourse* course = find_rally_course(&world);
    using Phase = RallyStage::Phase;

    int64_t bank_before_reconnect = 0;
    for (int stage = 1; stage <= RallyCourse::kStageCount; ++stage) {
        for (int i = 0; i < 2000 && rally.server.get_go_tick() == 0; ++i) rally.tick();
        const uint64_t go = rally.server.get_go_tick();
        CHECK(go != 0 && course->get_stage() == stage);
        while (rally.server.get_tick() <= go) rally.tick();
        // Every connected driver starts each stage ranked, whatever happened before.
        for (int slot = 0; slot < 3; ++slot) {
            CHECK(host->get_driver(slot)->present && host->get_driver(slot)->ranked);
            CHECK(host->get_driver(slot)->ranked_starts == stage);
        }
        // Long clocks for the two drivers, so they finish.
        host->edit_driver(0)->time_remaining = 90;
        host->edit_driver(1)->time_remaining = 90;

        if (stage == 3) {
            // Slot 1 drops mid-stage and comes back: same bank and stages,
            // unranked for the rest of this stage.
            for (int i = 0; i < 60; ++i) rally.tick();
            bank_before_reconnect = host->get_driver(1)->bank;
            const int stages_before = host->get_driver(1)->completed_stages;
            driver_in(rally, 1)->conn->close();
            for (int i = 0; i < 4; ++i) rally.tick();
            CHECK(!host->get_driver(1)->present);
            Driver& back = rally.join(1, 2, &saves);
            back.steering = true;
            for (int i = 0; i < 30 && !host->get_driver(1)->present; ++i) rally.tick();
            CHECK(host->get_driver(1)->present && !host->get_driver(1)->ranked);
            CHECK(host->get_driver(1)->bank == bank_before_reconnect);
            CHECK(host->get_driver(1)->completed_stages == stages_before);
            CHECK(host->get_driver(1)->ranked_starts == stage);
        }

        for (int i = 0; i < 12000 && host->get_phase() == Phase::Racing; ++i) rally.tick();
        CHECK(host->get_phase() == (stage < RallyCourse::kStageCount ? Phase::ServicePark : Phase::Results));
        // A timeout earns nothing for the stage and leaves the bank intact.
        CHECK(host->get_driver(2)->completed_stages == 0 && host->get_driver(2)->bank == 0);
        if (stage == 3) {
            // No payout for the reconnected driver's stage.
            CHECK(host->get_driver(1)->bank == bank_before_reconnect);
        } else {
            CHECK(host->get_driver(0)->completed_stages == stage);
        }
        if (stage == RallyCourse::kStageCount) break;

        // Every driver sees the Service Park.
        for (int i = 0; i < 40; ++i) rally.tick();
        for (Driver& driver : rally.drivers) {
            if (driver.conn->get_state() == Connection::State::Closed) continue;
            CHECK(find_rally_stage(driver.tree.get())->get_phase() == Phase::ServicePark);
        }
        Driver& buyer = *driver_in(rally, 0);
        if (stage == 1) {
            // Gravel tyres: two rows down from READY. Charged at once and fitted.
            const int64_t bank = host->get_driver(0)->bank;
            CHECK(bank >= 40);
            tap(rally, buyer, "move_down");
            tap(rally, buyer, "move_down");
            tap(rally, buyer, "ui_accept");
            for (int i = 0; i < 10; ++i) rally.tick();
            CHECK(host->get_driver(0)->bank == bank - 40);
            CHECK(find_rally_car(&world, 0)->get_tyre() == TyreKind::Gravel);
            // Drivers 0 and 1 are ready; driver 2 never presses Ready, so the
            // grid waits for the deadline and the purchase stands.
            tap(rally, buyer, "move_up");
            tap(rally, buyer, "move_up");
            tap(rally, buyer, "ui_accept");
            tap(rally, *driver_in(rally, 1), "ui_accept");
            const uint64_t deadline = host->get_service_deadline();
            for (int i = 0; i < 2000 && host->get_phase() == Phase::ServicePark; ++i) rally.tick();
            CHECK(rally.server.get_tick() >= deadline);
            CHECK(find_rally_car(&world, 0)->get_tyre() == TyreKind::Gravel);
            continue;
        }
        if (stage == 7) {
            // A tie: equal banks share a place, for the host and every driver.
            host->edit_driver(0)->bank = 500;
            host->edit_driver(1)->bank = 500;
            for (int i = 0; i < 10; ++i) rally.tick();
            const auto standings = host->get_standings();
            CHECK(standings.size() == 3);
            CHECK(standings.size() == 3 && standings[0].place == 1 && standings[1].place == 1 &&
                  standings[2].place == 3 && standings[2].slot == 2);
            const auto seen = find_rally_stage(driver_in(rally, 2)->tree.get())->get_standings();
            CHECK(seen.size() == 3 && seen[1].place == 1 && seen[2].place == 3);
        }
        // Everyone ready: the next grid comes at once.
        for (int slot = 0; slot < 3; ++slot) tap(rally, *driver_in(rally, slot), "ui_accept");
        for (int i = 0; i < 20 && host->get_phase() == Phase::ServicePark; ++i) rally.tick();
        CHECK(host->get_phase() == Phase::Racing);
    }

    // The end: standings by bank, shown to every driver, and nothing saved.
    for (int i = 0; i < 20; ++i) rally.tick();
    CHECK(host->get_phase() == Phase::Results);
    const auto standings = host->get_standings();
    CHECK(standings.size() == 3 && standings.back().slot == 2);
    for (int slot = 0; slot < 3; ++slot) {
        const RallyStage* view = find_rally_stage(driver_in(rally, slot)->tree.get());
        CHECK(view->get_phase() == Phase::Results && !view->has_host_left());
        CHECK(view->get_standings().size() == 3);
    }
    CHECK(saves.writes == 0);
    std::printf("rally net: eight stages, final banks %lld %lld %lld\n",
                static_cast<long long>(host->get_driver(0)->bank), static_cast<long long>(host->get_driver(1)->bank),
                static_cast<long long>(host->get_driver(2)->bank));

    // The host's channel goes: the driver keeps the standings on screen.
    Driver& last = *driver_in(rally, 2);
    last.conn->close();
    rally.tick();
    CHECK(find_rally_stage(last.tree.get())->has_host_left());
    CHECK(find_rally_stage(last.tree.get())->get_phase() == Phase::Results);
}

// One device in a room: an account, a room session and a rally.
struct RoomDevice {
    RoomDevice(const NodeRegistry& registry, RoomConnections& connections, const std::string& id)
        : account(&http, write_account(id)), ip("192.168.1.10") {
        account.load();
        tree.registry = &registry;
        tree.res_root = ".";
        tree.online = &account;
        room = tree.get_root()->add_child<ServerSession>(account, &ip, &connections);
        tree.server_session = room;
        net = tree.get_root()->add_child<RallyNetSession>();
        go("res://scenes/room.scene");
    }

    static std::string write_account(const std::string& id) {
        const std::filesystem::path dir = "test-tmp/rally-room";
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        const std::string path = (dir / id).string();
        CHECK(write_credential(path, Credential{"https://service.test", id, id, id + ".r.s.t"}));
        return path;
    }

    void go(const char* scene) {
        SceneError error;
        CHECK(tree.change_scene_now(scene, &error));
    }
    void advance() { tree.advance(tree.get_physics_delta()); }

    RoomHttp http;
    OnlineAccount account;
    FixedLocalIpProvider ip;
    SceneTree tree;
    ServerSession* room = nullptr;
    RallyNetSession* net = nullptr;
};

// Through the real room: a driver who leaves the rally but stays in the
// room frees their slot, holds nobody up and gets back in at the first try.
void test_leave_and_rejoin_through_the_room() {
    constexpr const char* kRally = "res://scenes/time_to_spare.scene";
    constexpr const char* kRoom = "res://scenes/room.scene";
    NodeRegistry reg = make_registry();
    reg.add<RoomScreenStub>("RoomScreen");
    RoomConnections connections;
    RoomDevice host(reg, connections, "p_host");
    RoomDevice guest(reg, connections, "p_guest");
    auto run = [&](int ticks) {
        for (int i = 0; i < ticks; ++i) {
            host.advance();
            guest.advance();
        }
    };

    host.room->start_hosting(4);
    host.advance();
    host.account.wait();
    host.advance();
    guest.room->refresh_servers();
    guest.advance();
    guest.account.wait();
    guest.advance();
    CHECK(guest.room->join_server(0));
    run(4);
    CHECK(host.room->get_members().size() == 2);

    host.go(kRally);
    run(20);
    RallyServer* server = host.net->server();
    CHECK(server && guest.net->is_active());
    if (!server) return;
    RallyStage* stage = server->stage();
    while (server->get_go_tick() == 0 || server->get_tick() < server->get_go_tick() + 30) run(1);
    CHECK(stage->get_driver(1)->present && stage->get_driver(1)->ranked);

    // Something to lose: a bank, an engine and gravel tyres.
    stage->edit_driver(1)->bank = 55;
    stage->edit_driver(1)->owns_engine_upgrade = true;
    stage->edit_driver(1)->owned_tyres |= 1u << static_cast<unsigned>(TyreKind::Gravel);
    find_rally_car(&server->world(), 1)->set_engine_upgraded(true);
    find_rally_car(&server->world(), 1)->set_tyre(TyreKind::Gravel);

    auto check_gone = [&] {
        CHECK(guest.room->is_in_room() && host.room->get_members().size() == 2);
        CHECK(!stage->get_driver(1)->present);
        CHECK(!server->is_client_connected(1));
        CHECK(host.net->host()->slots().get_member(1).empty());
    };
    auto check_back = [&] {
        CHECK(guest.tree.get_current_scene_path() == kRally);
        CHECK(guest.net->client() && guest.net->client()->is_welcomed());
        CHECK(host.net->host()->slots().get_member(1) == "p_guest");
        const RallyDriver* driver = stage->get_driver(1);
        CHECK(driver->present && !driver->ranked);
        CHECK(driver->bank == 55 && driver->owns_engine_upgrade && driver->owns_tyre(TyreKind::Gravel));
        const RallyCar* car = find_rally_car(&server->world(), 1);
        CHECK(car && car->has_engine_upgrade() && car->get_tyre() == TyreKind::Gravel);
    };

    // Away for longer than the room buffers messages for, then back.
    guest.go(kRoom);
    run(4);
    check_gone();
    run(300);
    CHECK(guest.room->request_join_match());
    run(12);
    check_back();

    // Out and in again before the host has heard about either.
    guest.go(kRoom);
    CHECK(guest.room->request_join_match());
    run(12);
    check_back();

    // Two presses of Join: the second doesn't cost the driver their result.
    guest.go(kRoom);
    run(4);
    CHECK(guest.room->request_join_match());
    guest.advance();
    host.advance();
    CHECK(guest.room->request_join_match());
    run(12);
    check_back();

    // Back in by opening the rally itself, without the Room screen's Join.
    guest.go(kRoom);
    run(4);
    check_gone();
    guest.go(kRally);
    run(12);
    check_back();

    // Gone for good: neither the stage nor the Service Park waits.
    guest.go(kRoom);
    run(4);
    check_gone();
    stage->edit_driver(0)->time_remaining = 0.01f;
    run(4);
    CHECK(stage->get_phase() == RallyStage::Phase::ServicePark);
    stage->edit_driver(0)->ready = true;
    run(4);
    CHECK(stage->get_phase() == RallyStage::Phase::Racing);

    // The host restarts the rally: a driver who left isn't given a slot.
    host.go(kRally);
    run(4);
    CHECK(host.net->host() && host.net->host()->slots().get_member(1).empty());

    host.room->shutdown();
    guest.room->shutdown();
    host.account.wait();
    guest.account.wait();
}

}  // namespace

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    // One part by name, or all of them.
    const std::string part = argc > 1 ? argv[1] : "all";
    bool ran = false;
    auto run = [&](const char* name, void (*test)()) {
        if (part != "all" && part != name) return;
        ran = true;
        test();
    };
    run("stage", test_four_drivers_one_stage);
    run("lead", test_lead_follows_the_connection);
    run("gap", test_gap_between_screens);
    run("even", test_rivals_move_evenly);
    run("joins", test_late_loading_and_mid_stage_join);
    run("room", test_leave_and_rejoin_through_the_room);
    run("eight_stages", test_eight_stage_rally);
    if (part == "report") {
        print_views();
        return 0;
    }
    if (!ran) {
        std::printf("unknown part: %s\n", part.c_str());
        return 2;
    }
    if (g_failures > 0) {
        std::printf("%d failures\n", g_failures);
        return 1;
    }
    std::printf("all rally net tests passed\n");
    return 0;
}

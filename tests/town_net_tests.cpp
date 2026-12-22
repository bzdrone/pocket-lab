// Networked Town Sweep over virtual connections with uneven latency: what the
// two players see of each other and of the enemies, compared with the host.
// `town_net_tests report` prints measurements for a range of delays.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "engine/net/virtual_connection.h"
#include "engine/scene_file.h"
#include "engine/scene_tree.h"
#include "features/vehicle_combat.h"
#include "game/common.h"
#include "game/scenes.h"
#include "game/town_net.h"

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
    register_vehicle_combat_types(registry);
    register_town_sweep_types(registry);
    return registry;
}

// Every vehicle, in the same order in every world: the crew, then enemies in
// the order they appeared.
std::vector<ControlledVehicle*> vehicles_in(SceneTree& tree) {
    std::vector<ControlledVehicle*> found;
    for (Node* node : tree.get_nodes_in_group("vehicles")) found.push_back(as_controlled_vehicle(node));
    return found;
}

ControlledVehicle* tank_of(SceneTree& tree, int slot) {
    const auto crews = tree.get_nodes_in_group("town_crew");
    if (crews.empty()) return nullptr;
    return as_controlled_vehicle(crews.front()->get_node(slot == 0 ? "You/Tank" : "Wingman/Tank"));
}

struct Player {
    std::unique_ptr<SceneTree> tree;
    std::unique_ptr<TownClient> client;
    DelayedConnection* conn = nullptr;
    int slot = 0;
    uint32_t random = 1;
    int hold = 0;  // ticks until the controls change
    BotVehicleController* bot = nullptr;  // plays instead, when set
    bool shooting = false;
};

struct Town {
    explicit Town(const NodeRegistry& reg, ReplicationOptions options = {}) : registry(reg), server(options) {
        host_tree.registry = &registry;
        host_tree.res_root = ".";
    }

    bool start() { return server.start(host_tree, 2); }

    Player& join(int slot, uint64_t delay) {
        auto pair = create_virtual_connection_pair();
        server.add_client(slot, std::move(pair.a));
        auto delayed = std::make_unique<DelayedConnection>(std::move(pair.b), delay);
        Player player;
        player.slot = slot;
        player.conn = delayed.get();
        player.random = 7u + static_cast<uint32_t>(slot);
        player.tree = std::make_unique<SceneTree>();
        player.tree->registry = &registry;
        player.tree->res_root = ".";
        player.tree->get_root()->add_child<TownCoopConfig>(2, false);
        player.tree->get_root()->add_child<CosmeticLayer>();
        SceneError error;
        if (!player.tree->change_scene_now("res://scenes/townsweep.scene", &error)) {
            std::printf("scene error: %s\n", error.to_string().c_str());
        }
        player.client = std::make_unique<TownClient>(std::move(delayed));
        players.push_back(std::move(player));
        return players.back();
    }

    // Drives about, choosing new controls every `calm` ticks or so.
    static void wander(Player& player, int calm) {
        if (--player.hold > 0) return;
        player.random = player.random * 1664525u + 1013904223u;
        const uint32_t r = player.random >> 12;
        player.hold = calm / 2 + static_cast<int>(r % static_cast<uint32_t>(calm));
        Input& input = player.tree->input();
        const uint32_t turn = (r >> 7) % 4, drive = (r >> 10) % 8;
        input.set_action_strength("move_left", turn == 1 ? 1.0f : 0.0f);
        input.set_action_strength("move_right", turn == 2 ? 1.0f : 0.0f);
        input.set_action_strength("move_up", drive < 6 ? 1.0f : 0.0f);
        input.set_action_strength("move_down", drive == 7 ? 1.0f : 0.0f);
        input.set_action_strength("fire", player.shooting && (r >> 14) % 3 == 0 ? 1.0f : 0.0f);
    }

    // The bot that plays for --autoplay, one per player.
    void add_bots() {
        for (Player& player : players) {
            Value role;
            role.type = Value::Type::String;
            role.string = "hunt";
            Value fixed_gun;
            fixed_gun.type = Value::Type::Bool;
            fixed_gun.boolean = true;
            Node* bot = player.tree->get_root()->add_child(registry.create("BotController"));
            CHECK(bot->set("role", role) && bot->set("fixed_gun", fixed_gun));
            CHECK(bot->set("seed", Value::of(100.0 + player.slot)));
            player.bot = static_cast<BotVehicleController*>(bot);
        }
    }

    static void play(Player& player) {
        const ControlledVehicle* tank = tank_of(*player.tree, player.slot);
        const bool playing = tank && tank->visible;
        const Drive want = playing ? player.bot->drive(*tank, player.tree->get_physics_delta()) : Drive{};
        Input& input = player.tree->input();
        input.set_action_strength("move_left", want.turn < -0.25f ? 1.0f : 0.0f);
        input.set_action_strength("move_right", want.turn > 0.25f ? 1.0f : 0.0f);
        input.set_action_strength("move_up", want.drive > 0 ? 1.0f : 0.0f);
        input.set_action_strength("move_down", want.drive < 0 ? 1.0f : 0.0f);
        input.set_action_strength("fire", playing && player.bot->wants_fire(*tank) ? 1.0f : 0.0f);
    }

    void tick() {
        server.step_tick();
        for (Player& player : players) {
            if (player.bot) play(player);
            else if (calm > 0) wander(player, calm);
            player.conn->step();
            const auto start = std::chrono::steady_clock::now();
            player.client->advance_tick(*player.tree);
            const std::chrono::duration<double, std::micro> took = std::chrono::steady_clock::now() - start;
            client_us += took.count();
            ++client_ticks;
        }
    }

    int calm = 0;
    double client_us = 0;
    int client_ticks = 0;

    const NodeRegistry& registry;
    SceneTree host_tree;
    TownServer server;
    std::deque<Player> players;
};

// How a kind of vehicle moves on a screen: how often its drawn movement is
// off by more than half a tick's travel at its speed, and the worst error.
struct Motion {
    int samples = 0, uneven = 0;
    double worst = 0;
    double share() const { return samples > 0 ? 100.0 * uneven / samples : 0; }
    void add(double moved, double travel) {
        const double error = std::fabs(moved - travel);
        ++samples;
        uneven += error > travel / 2;
        worst = std::max(worst, error);
    }
};

// How far apart two screens show the same vehicle at the same moment.
struct Gap {
    int samples = 0;
    double sum = 0, worst = 0;
    double mean() const { return samples > 0 ? sum / samples : 0; }
    void add(double pixels) {
        ++samples;
        sum += pixels;
        worst = std::max(worst, pixels);
    }
};

struct Views {
    bool ok = false;
    Motion own, teammate, enemies;
    Motion host;  // every vehicle in the host's world, for comparison
    Gap crew_gap, enemy_gap;
    double client_us = 0;
};

struct Outing {
    const char* name;
    uint64_t delays[2];
    int calm = 90;  // ticks between changes of mind
    bool bots = false;
};

Views watch_town(const Outing& outing, int ticks = 900) {
    Views views;
    const NodeRegistry reg = make_registry();
    Town town(reg);
    if (!town.start()) return views;
    for (int slot = 0; slot < 2; ++slot) {
        // The host's own client is always in step with it.
        town.join(slot, outing.delays[slot]).conn->set_uneven(slot != 0);
        // Nobody dies, so there is always something to compare.
        ControlledVehicle* tank = tank_of(town.server.world(), slot);
        if (!tank) return views;
        Value health;
        health.type = Value::Type::Number;
        health.number = 1000000;
        if (!tank->set("max_health", health)) return views;
        tank->heal(1000000);
    }
    for (int i = 0; i < 60; ++i) town.tick();
    town.calm = outing.calm;
    if (outing.bots) town.add_bots();
    town.client_us = 0;
    town.client_ticks = 0;
    std::vector<std::pair<const ControlledVehicle*, Vec2>> last[3];
    for (int i = 0; i < ticks; ++i) {
        town.tick();
        std::vector<ControlledVehicle*> seen[3] = {vehicles_in(*town.players[0].tree),
                                                   vehicles_in(*town.players[1].tree),
                                                   vehicles_in(town.server.world())};
        for (int view = 0; view < 3; ++view) {
            std::vector<std::pair<const ControlledVehicle*, Vec2>> now;
            for (size_t v = 0; v < seen[view].size(); ++v) {
                const ControlledVehicle* body = seen[view][v];
                const Vec2 drawn = body->get_drawn_pose().position;
                now.push_back({body, drawn});
                const double travel = static_cast<double>(body->velocity.length()) / 60;
                if (travel < 0.5 || !body->visible) continue;
                for (const auto& [node, at] : last[view]) {
                    if (node != body) continue;
                    Motion& motion = view == 2 ? views.host
                                     : v > 1   ? views.enemies
                                     : static_cast<int>(v) == view ? views.own : views.teammate;
                    motion.add(static_cast<double>((drawn - at).length()), travel);
                }
            }
            last[view] = std::move(now);
        }
        if (seen[0].size() != seen[1].size()) continue;  // one has heard of a spawn first
        for (size_t v = 0; v < seen[0].size(); ++v) {
            if (!seen[0][v]->visible || !seen[1][v]->visible) continue;
            if (seen[0][v]->velocity.length() < 30) continue;
            const Vec2 apart = seen[0][v]->get_drawn_pose().position - seen[1][v]->get_drawn_pose().position;
            (v > 1 ? views.enemy_gap : views.crew_gap).add(static_cast<double>(apart.length()));
        }
    }
    views.client_us = town.client_us / town.client_ticks;
    views.ok = views.own.samples > 300 && views.teammate.samples > 300 && views.enemies.samples > 300;
    return views;
}

// How many shells the host fired, and how many each screen showed.
struct Shells {
    int fired = 0;
    int at_once[2] = {};  // when the screen's own simulation fired
    int late[2] = {};     // only when the host's news came
    int get_shown(int view) const { return at_once[view] + late[view]; }
};

Shells count_shells(uint64_t delay, bool shooting, int ticks = 1200) {
    Shells shells;
    const NodeRegistry reg = make_registry();
    Town town(reg);
    if (!town.start()) return shells;
    for (int slot = 0; slot < 2; ++slot) {
        Player& player = town.join(slot, slot == 0 ? 0 : delay);
        player.conn->set_uneven(slot != 0);
        player.shooting = shooting;
        if (ControlledVehicle* tank = tank_of(town.server.world(), slot)) {
            tank->set("max_health", Value::of(1000000.0));
            tank->heal(1000000);
        }
    }
    town.calm = 30;
    size_t index = town_index(town.server.world());
    find_events(&town.server.world())->fired.connect([&](const FiredShot&) { ++shells.fired; });
    // The first town only: the next has its own events.
    for (int i = 0; i < ticks && town_index(town.server.world()) == index; ++i) town.tick();
    for (int view = 0; view < 2; ++view) {
        const auto* layer = static_cast<CosmeticLayer*>(town.players[static_cast<size_t>(view)].tree->cosmetic_root);
        shells.at_once[view] = layer->presented_shots;
        shells.late[view] = layer->late_shots;
    }
    return shells;
}

// Measurements, not a test: town_net_tests report
void print_views() {
    const Outing outings[] = {
        {"same PC", {0, 0}},          {"17 ms", {0, 1}},          {"50 ms", {0, 3}},
        {"100 ms", {0, 6}},           {"150 ms", {0, 9}},         {"both 50 ms", {3, 3}},
        {"both 100 ms", {6, 6}},      {"erratic, same PC", {0, 0}, 15},
        {"erratic, 50 ms", {0, 3}, 15}, {"erratic, 100 ms", {0, 6}, 15}, {"erratic, 150 ms", {0, 9}, 15},
        {"bots, same PC", {0, 0}, 0, true}, {"bots, 50 ms", {0, 3}, 0, true},
        {"bots, 100 ms", {0, 6}, 0, true},  {"bots, 150 ms", {0, 9}, 0, true},
    };
    for (const Outing& outing : outings) {
        const Views v = watch_town(outing);
        std::printf("%-17s tanks %5.1f px apart (worst %5.1f), enemies %4.1f (%5.1f) | uneven: own %4.1f%% (%4.1f px), "
                    "teammate %4.1f%% (%4.1f), enemies %4.1f%% (%4.1f), host %4.1f%% (%4.1f) | %.0f us a tick%s\n",
                    outing.name, v.crew_gap.mean(), v.crew_gap.worst, v.enemy_gap.mean(), v.enemy_gap.worst,
                    v.own.share(), v.own.worst, v.teammate.share(), v.teammate.worst, v.enemies.share(),
                    v.enemies.worst, v.host.share(), v.host.worst, v.client_us, v.ok ? "" : " (too few samples)");
    }
    for (const bool shooting : {false, true}) {
        for (const uint64_t delay : {0, 3, 6, 9}) {
            const Shells s = count_shells(delay, shooting);
            std::printf("%s, one-way delay %d: %d shells fired | host's screen %d at once, %d late | other screen %d at once, %d late\n",
                        shooting ? "everyone shoots" : "enemies shoot", static_cast<int>(delay), s.fired, s.at_once[0],
                        s.late[0], s.at_once[1], s.late[1]);
        }
    }
}

// Once the news of a change of controls has arrived, a screen shows exactly
// what the host does at that tick. A player's own tank is never wrong.
void test_screens_agree_with_the_host() {
    for (const uint64_t delay : {0, 3, 9}) {
        const NodeRegistry reg = make_registry();
        Town town(reg);
        CHECK(town.start());
        town.join(0, 0);
        town.join(1, delay).conn->set_uneven(true);
        for (int i = 0; i < 150; ++i) town.tick();
        town.calm = 40;
        struct Truth {
            Vec2 at[2];
            uint64_t changed = 0;  // when the first player's controls last did
        };
        std::map<uint64_t, Truth> truth;
        struct Seen {
            uint64_t tick, news;
            Vec2 at[2];
        };
        std::vector<Seen> seen;
        PlayerInput last{};
        uint64_t changed = 0;
        const int late = town.server.get_late_commands();
        for (int i = 0; i < 420; ++i) {
            town.tick();
            SceneTree& world = town.server.world();
            const PlayerInput input = tank_of(world, 0)->last_input;
            if (input.turn != last.turn || input.drive != last.drive) changed = town.server.get_tick();
            last = input;
            truth[town.server.get_tick()] = {{tank_of(world, 0)->position, tank_of(world, 1)->position}, changed};
            const TownClient& client = *town.players[1].client;
            SceneTree& view = *town.players[1].tree;
            seen.push_back({client.get_present_tick(), client.get_rollback().get_snapshot_tick(),
                            {tank_of(view, 0)->position, tank_of(view, 1)->position}});
        }
        int compared = 0, unheard = 0;
        double teammate = 0, own = 0;
        for (const Seen& s : seen) {
            const auto it = truth.find(s.tick);
            if (it == truth.end()) continue;
            own = std::max(own, static_cast<double>((it->second.at[1] - s.at[1]).length()));
            if (it->second.changed > s.news) {
                ++unheard;
                continue;
            }
            ++compared;
            teammate = std::max(teammate, static_cast<double>((it->second.at[0] - s.at[0]).length()));
        }
        std::printf("town net: one-way delay %d, own tank off by %.2f px, teammate by %.2f px in %d ticks "
                    "(%d more with a change not heard of)\n",
                    static_cast<int>(delay), own, teammate, compared, unheard);
        CHECK(compared > 100 && own < 0.01 && teammate < 0.01);
        CHECK(town.server.get_late_commands() == late);
    }
}

// Everything moves as evenly on a player's screen as in the host's world,
// although snapshots come every third tick and don't arrive evenly.
void test_vehicles_move_evenly() {
    const Views v = watch_town({"uneven", {0, 3}}, 600);
    std::printf("town net: enemies %.1f%% uneven, teammate %.1f%%, own %.1f%%, on the host %.1f%%\n",
                v.enemies.share(), v.teammate.share(), v.own.share(), v.host.share());
    CHECK(v.ok);
    CHECK(v.enemies.share() < 1);
    CHECK(v.teammate.share() < 8);  // a change of mind has to show somewhere
    CHECK(v.own.share() < v.host.share() + 2);
}

// Two bots hunting, fighting and changing their minds, not just driving.
void test_bots_play_over_the_network() {
    const Views v = watch_town({"bots, 100 ms", {0, 6}, 0, true}, 1200);
    std::printf("bots: enemies uneven %.1f%%, teammate %.1f%%, own %.1f%%, tanks %.1f px apart\n", v.enemies.share(),
                v.teammate.share(), v.own.share(), v.crew_gap.mean());
    CHECK(v.ok);
    CHECK(v.enemies.share() < 2);
    CHECK(v.own.share() < 2);
    CHECK(v.crew_gap.mean() < 20);
}

// Each bot sees only the other's tank, yet they find different things to do,
// and neither gets stuck, such as at a repair it can't use.
void test_bots_split_up() {
    const NodeRegistry reg = make_registry();
    int ticks = 0, close = 0, same_goal = 0, stuck = 0;
    for (int game = 0; game < 4; ++game) {
        Town town(reg);
        CHECK(town.start());
        for (int slot = 0; slot < 2; ++slot) {
            town.join(slot, static_cast<uint64_t>(slot));
            if (ControlledVehicle* tank = tank_of(town.server.world(), slot)) {
                tank->set("max_health", Value::of(1000000.0));
                tank->heal(1000000);
            }
        }
        for (int i = 0; i < 30; ++i) town.tick();
        town.add_bots();
        for (Player& player : town.players) player.bot->set("seed", Value::of(10.0 * game + player.slot + 1));
        Vec2 place[2];
        int still[2] = {};
        for (int i = 0; i < 1800 && find_match(&town.server.world())->is_playing(); ++i) {
            town.tick();
            const NavNodeId goals[2] = {town.players[0].bot->get_goal_node(), town.players[1].bot->get_goal_node()};
            if (goals[0] == kInvalidNavNode || goals[1] == kInvalidNavNode) continue;
            ++ticks;
            same_goal += goals[0] == goals[1];
            const Vec2 apart = tank_of(town.server.world(), 0)->position - tank_of(town.server.world(), 1)->position;
            close += apart.length() < 100;
            for (int slot = 0; slot < 2; ++slot) {
                const Vec2 at = tank_of(town.server.world(), slot)->position;
                still[slot] = (at - place[slot]).length() < 4 ? still[slot] + 1 : 0;
                if (still[slot] == 0) place[slot] = at;
                stuck += still[slot] > 240;
            }
        }
    }
    std::printf("bots: same goal %d%%, within 100 px %d%%, still over 4 s %d%% of %d ticks\n",
                100 * same_goal / std::max(ticks, 1), 100 * close / std::max(ticks, 1),
                50 * stuck / std::max(ticks, 1), ticks);
    CHECK(ticks > 1800);
    CHECK(same_goal * 100 < ticks * 35);
    CHECK(close * 100 < ticks * 30);
    CHECK(stuck * 50 < ticks * 5);
}

// Removes the last enemy as if a player had destroyed it.
void destroy_an_enemy(SceneTree& world) {
    const auto vehicles = vehicles_in(world);
    Events* events = find_events(&world);
    if (vehicles.size() < 3 || !events || !find_match(&world)->is_playing()) return;
    Node* unit = vehicles.back()->get_parent();
    UnitDestroyed event;
    event.victim_id = combat_player_id(*unit);
    event.victim_team = 1;
    event.attacker_team = 0;
    event.points = 100;
    events->unit_destroyed.emit(event);
    unit->queue_free();
}

// Two players fight their way into the next town with so little bandwidth
// that many snapshots leave vehicles out. Enemies come and go and tanks are
// destroyed; the screens keep up with all of it.
void test_long_game_on_a_tight_budget() {
    const NodeRegistry reg = make_registry();
    ReplicationOptions options;
    options.budget = 120;
    Town town(reg, options);
    CHECK(town.start());
    town.join(0, 0);
    town.join(1, 4).conn->set_uneven(true);
    for (Player& player : town.players) player.shooting = true;
    town.calm = 40;
    int lives = 50;
    find_lives(&town.server.world())->lives = lives;
    int lost = 0;
    double enemy_off = 0;
    int compared = 0;
    for (int i = 0; i < 3600; ++i) {
        if (i > 2400 && i % 25 == 0) destroy_an_enemy(town.server.world());
        town.tick();
        if (const Lives* counter = find_lives(&town.server.world())) {  // none between towns
            lost += counter->lives == lives - 1;
            lives = counter->lives;
        }
        const auto truth = vehicles_in(town.server.world());
        const auto seen = vehicles_in(*town.players[0].tree);
        if (seen.size() != truth.size()) continue;
        for (size_t v = 2; v < seen.size(); ++v) {
            enemy_off += static_cast<double>((seen[v]->position - truth[v]->position).length());
            ++compared;
        }
    }
    town.calm = 0;
    for (Player& player : town.players) player.tree->input().release_all();
    for (int i = 0; i < 300; ++i) town.tick();  // longer than a town takes to change
    const ReplicationStats& stats = town.server.stats();
    std::printf("town net: %.1f vehicles left out of a snapshot, town %d, %d tanks lost, enemies off by %.1f px\n",
                static_cast<double>(stats.deferred) / static_cast<double>(stats.packets),
                static_cast<int>(town_index(town.server.world())) + 1, lost,
                enemy_off / std::max(compared, 1));
    CHECK(stats.deferred > stats.packets / 2);
    CHECK(compared > 1000 && enemy_off / std::max(compared, 1) < 6);
    CHECK(lost > 2);
    CHECK(town_index(town.server.world()) > 0);
    const auto truth = vehicles_in(town.server.world());
    for (Player& player : town.players) {
        CHECK(player.client->get_bad_snapshots() == 0);
        CHECK(player.client->get_removes() > 0);
        CHECK(player.tree->get_prediction_violations() == 0);
        CHECK(town_index(*player.tree) == town_index(town.server.world()));
        CHECK(find_lives(player.tree.get())->lives == find_lives(&town.server.world())->lives);
        const auto seen = vehicles_in(*player.tree);
        CHECK(seen.size() == truth.size());
        // Both tanks have stopped, so every screen has them in the same place.
        for (size_t v = 0; v < 2 && seen.size() == truth.size(); ++v) {
            CHECK((seen[v]->position - truth[v]->position).length() < 1);
            CHECK(seen[v]->get_health() == truth[v]->get_health());
        }
    }
}

// A shell guessed by the screen's own simulation isn't shown again when the
// host's news of it comes.
void test_shells_are_shown_once() {
    for (const uint64_t delay : {0, 6}) {
        const Shells s = count_shells(delay, false);
        std::printf("town net: one-way delay %d, %d shells, shown %d and %d\n", static_cast<int>(delay), s.fired,
                    s.get_shown(0), s.get_shown(1));
        CHECK(s.fired > 10);
        for (int view = 0; view < 2; ++view) CHECK(std::abs(s.get_shown(view) - s.fired) <= 3);
    }
}

// A changed client can send any numbers. The host drives with them only as
// far as a player's controls could go.
void test_host_limits_a_clients_controls() {
    const NodeRegistry registry = make_registry();
    const auto drive = [&registry](float turn, float speed) {
        Town town(registry);
        CHECK(town.start());
        auto pair = create_virtual_connection_pair();
        CHECK(town.server.add_client(0, std::move(pair.a)));
        const auto crews = town.server.world().get_nodes_in_group("town_crew");
        CHECK(!crews.empty());
        const auto* tank = crews.empty() ? nullptr : as_controlled_vehicle(crews.front()->get_node("You/Tank"));
        CHECK(tank);
        double furthest = 0;
        for (int i = 0; tank && i < 30; ++i) {
            StateBuffer message;
            message.put(uint8_t{2});  // an input for the next tick
            message.put(town.server.get_tick() + 1);
            message.put(turn);
            message.put(speed);
            message.put(false);
            pair.b->send(message.as_string_view());
            const Vec2 before = tank->position;
            town.server.step_tick();
            const double moved = (tank->position - before).length();
            CHECK(std::isfinite(moved) && std::isfinite(tank->heading));
            furthest = std::max(furthest, moved);
        }
        return furthest;
    };
    const double honest = drive(0, 1);
    CHECK(honest > 0);
    CHECK(drive(0, 50) <= honest + 0.001);
    CHECK(drive(0, -50) <= honest + 0.001);
    CHECK(drive(NAN, NAN) == 0);
    CHECK(drive(INFINITY, 1) <= honest + 0.001);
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
    run("agree", test_screens_agree_with_the_host);
    run("even", test_vehicles_move_evenly);
    run("bots", test_bots_play_over_the_network);
    run("split_up", test_bots_split_up);
    run("shells", test_shells_are_shown_once);
    run("long_game", test_long_game_on_a_tight_budget);
    run("bad_input", test_host_limits_a_clients_controls);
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
    std::printf("all town net tests passed\n");
    return 0;
}

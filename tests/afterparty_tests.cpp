#include <cstdio>
#include <cstdlib>

#include "engine/scene_file.h"
#include "engine/scene_tree.h"
#include "game/scenes.h"
#include "games/afterparty/afterparty.h"

using namespace pocket;
using namespace pocket::afterparty;

#define CHECK(test) do { if (!(test)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #test); std::exit(1); } } while (false)

static void test_weapons() {
    Stage stage;
    Round round;
    Events events;
    UnitDestroyed tag;
    round.reset(stage, 0);
    int fired = 0;
    events.fired.connect([&](const FiredShot& event) {
        ++fired;
        CHECK(event.tick == 42 && event.owner == 1 && event.team == 0);
    });
    CHECK(!round.fire(0, {}, events, 42));
    CHECK(round.fire(0, {1,0}, events, 42));
    CHECK(!round.fire(0, {1,0}, events, 42));
    CHECK(round.foam.size() == 1 && fired == 1);
    // A teammate in the lane is transparent. Attribution survives a kit swap.
    round.cast[2].feet = {185,280};
    round.cast[1].feet = {380,280};
    round.cast[0].mount.weapon = round.cast[2].mount.weapon;
    for (int tick=0; tick<100 && !tag.attacker_id; ++tick)
        tag = round.advance(stage, 1.f/60).tag;
    CHECK(tag.attacker_id == 1 && tag.victim_id == 2 && tag.weapon_id == "popper");
    CHECK(tag.attacker_team == 0 && tag.victim_team == 1);
    round.reset(stage, 0);
    round.cast[0].feet = {245,224};
    round.cast[1].feet = {460,224};
    CHECK(round.target(0,stage) != 1);
    CHECK(round.fire(0, {1,0}, events, 42));
    int misses = 0;
    for (int tick=0; tick<80; ++tick) {
        const Contacts result = round.advance(stage, 1.f/60);
        CHECK(!result.tag.attacker_id);
        if (result.player_missed) ++misses;
    }
    CHECK(round.foam.empty() && misses == 1);
    Events fan;
    round.cast[2].mount.tick(3);
    CHECK(round.fire(2, {1,0}, fan, 50));
    CHECK(round.foam.size() == 3 && round.foam.front().velocity.y < 0 && round.foam.back().velocity.y > 0);
    CHECK(round.cast[0].mount.cooldown > 0);
    const double interval = round.cast[0].mount.get_shot_interval();
    CHECK(round.cast[0].mount.cooldown == interval);
    round.cast[0].mount.tick(interval);
    round.cast[2].mount.tick(interval);
    CHECK(round.cast[0].mount.cooldown == 0 && round.cast[2].mount.cooldown > 0);
}

static void test_floor() {
    Stage stage;
    Round round;
    round.reset(stage, 0);
    auto& player = round.cast[0];
    player.feet = {275,224};
    for (int i=0; i<30; ++i) round.move(stage, {1,0}, 1.f/60);
    CHECK(player.feet.x > 275 && player.feet.x <= 293 && !player.moving);
    const real_t before = player.distance;
    round.move(stage, {0,1}, 1.f/60);
    CHECK(player.moving && player.distance > before && player.aim.y > 0);

    // Two contacts on one tick cannot produce a second concurrent score.
    round.reset(stage, 0);
    round.foam = {{round.cast[1].feet, {1,0}, 1, 1, 0, "popper"},
                  {round.cast[0].feet, {-1,0}, 1, 2, 1, "popper"}};
    const auto hit = round.advance(stage, 1.f/60).tag;
    CHECK(hit.attacker_id == 1 && hit.victim_id == 2);
}

static void test_personas() {
    const Profile latch{2,1,2,2}, zip{1,0,3,4};
    CHECK(headline(latch,zip) == "THE QUIET PRODUCER PUT THE PRANKSTER ON MUTE.");
    CHECK(headline(zip,latch) == "EVEN THE WISE ONE FELL FOR THAT FAKE-OUT.");
    CHECK(headline(latch,zip) != headline({0,1,2,2},zip));
    CHECK(headline(latch,zip) != headline(latch,{1,0,5,4}));
}

static void test_match(bool shooting) {
    NodeRegistry registry;
    register_engine_types(registry);
    register_common_types(registry);
    register_afterparty_types(registry);
    SceneTree tree;
    tree.registry = &registry;
    tree.res_root = ".";
    SceneError err;
    CHECK(tree.change_scene_now("res://scenes/afterparty.scene", &err));
    auto* game = static_cast<Afterparty*>(tree.get_current_scene());
    auto tap = [&](const char* name) {
        tree.input().press(name);
        tree.advance(1.0/60);
        tree.input().release(name);
        tree.advance(1.0/60);
    };
    CHECK(game->phase() == Phase::Role);
    tap("move_right");
    tap("ui_accept");
    CHECK(game->player().role == 3);
    tap("interact");
    for (int i=0; i<4; ++i) tap("ui_accept");
    CHECK(game->phase() == Phase::Versus && game->player().role == 2 && game->player().first == 1 &&
          game->player().second == 2 && game->player().habit == 2);
    tap("ui_accept");
    CHECK(game->phase() == Phase::Rally);
    const Vec2 spawn = game->round().cast[0].feet;
    tap("move_right");
    CHECK(game->round().cast[0].feet.x > spawn.x);
    int hits = 0;
    find_events(&tree)->unit_destroyed.connect([&](const UnitDestroyed& event) {
        ++hits;
        CHECK(event.victim_team != event.attacker_team && !event.weapon_id.empty());
        CHECK(event.attacker_id == game->tag().attacker_id && event.victim_id == game->tag().victim_id);
    });
    if (shooting) tree.input().press("fire");
    for (int tick=0; tick<5400 && game->phase() != Phase::Result; ++tick) {
        tree.advance(1.0/60);
        CHECK(game->points(0)+game->points(1) == hits);
        if (game->phase() == Phase::Feed) CHECK(game->tag().points == 1);
    }
    CHECK(game->phase() == Phase::Result);
    CHECK(hits >= 3 && hits <= 5 && (game->points(0) == 3 || game->points(1) == 3));
    std::printf("%s: %d-%d, %d ticks\n", shooting ? "fire" : "idle",game->points(0),game->points(1),int(tree.get_physics_tick()));
    tree.input().release("fire");
    tap("ui_accept");
    CHECK(game->phase() == Phase::Rally && game->points(0)+game->points(1) == 0);
    CHECK(game->player().first == 1 && game->round().foam.empty());
}

int main() {
    test_weapons();
    test_floor();
    test_personas();
    test_match(true);
    test_match(false);
}

#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include "engine/scene_file.h"
#include "engine/scene_tree.h"
#include "game/scenes.h"
#include "games/afterparty/afterparty.h"

using namespace pocket;
using namespace pocket::afterparty;

#define CHECK(test) do { if (!(test)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #test); std::exit(1); } } while (false)

struct TextCanvas : Canvas {
    std::vector<std::string> lines;
    bool shows(std::string_view line) const {
        return std::find(lines.begin(), lines.end(), line) != lines.end();
    }
    void backend_fill_rect(Vec2, Vec2, Color) override {}
    void backend_line(Vec2, Vec2, Color) override {}
    void backend_fill_convex(const Vec2*, int, Color) override {}
    void backend_text(Vec2 at, std::string_view text, Color, int size) override {
        CHECK(at.x >= 0 && at.x + 8 * size * text.size() <= 720);
        lines.emplace_back(text);
    }
};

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
    CHECK(headline(latch,zip) == "MUTED THE LAUGH TRACK.");
    CHECK(headline(zip,latch) == "WISE GUY. WRONG GUESS.");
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
    int hits = 0, impact_ticks = 0, resumed = 0;
    UnitDestroyed latest;
    find_events(&tree)->unit_destroyed.connect([&](const UnitDestroyed& event) {
        ++hits;
        CHECK(event.victim_team != event.attacker_team && !event.weapon_id.empty());
        latest = event;
    });
    if (shooting) tree.input().press("fire");
    for (int tick=0; tick<5400 && game->phase() != Phase::Result; ++tick) {
        tree.advance(1.0/60);
        CHECK(game->points(0)+game->points(1) == hits);
        CHECK(static_cast<int>(game->history().size()) == hits);
        if (game->phase() == Phase::Impact) {
            CHECK(++impact_ticks <= 21);  // Only the burst, not a multi-second feed pause.
            const auto& entry = game->history().back();
            CHECK(entry.hit.attacker_id == latest.attacker_id && entry.hit.victim_id == latest.victim_id);
            CHECK(entry.hit.weapon_id == latest.weapon_id && entry.hit.points == 1);
            CHECK(entry.kites == game->points(0) && entry.comets == game->points(1));
        } else if (impact_ticks > 0 && game->phase() == Phase::Rally) {
            ++resumed;
            impact_ticks = 0;
            // The latest caption remains on the active court, without the bios.
            TextCanvas hud;
            tree.draw(hud);
            CHECK(hud.shows(names[latest.attacker_id-1]) && hud.shows(names[latest.victim_id-1]));
            CHECK(hud.shows("TAGGED") && hud.shows(game->history().back().quip));
            for (const auto* role : roles) CHECK(!hud.shows(role));
            for (const auto& line : hud.lines) CHECK(line.find(" + ") == std::string::npos);
        }
    }
    CHECK(game->phase() == Phase::Result && resumed == hits-1);
    CHECK(hits >= 3 && hits <= 5 && (game->points(0) == 3 || game->points(1) == 3));
    std::printf("%s: %d-%d, %d ticks\n", shooting ? "fire" : "idle",game->points(0),game->points(1),int(tree.get_physics_tick()));
    tree.input().release("fire");
    auto check_history = [&](int newest) {
        TextCanvas recap;
        tree.draw(recap);
        CHECK(recap.shows("TAG HISTORY"));
        for (int i = 1; i <= hits; ++i) {
            const bool visible = i == newest || i == newest-1;
            CHECK(recap.shows("POINT " + std::to_string(i)) == visible);
            if (visible) {
                const auto& entry = game->history()[i-1];
                CHECK(entry.kites + entry.comets == i && recap.shows(entry.quip));
            }
        }
    };
    check_history(hits);
    tap("move_down");
    check_history(hits-1);
    tree.input().add_scroll(10);
    tree.advance(1.0/60);
    check_history(2);
    tap("move_up");
    check_history(3);
    tree.input().add_scroll(-10);
    tree.advance(1.0/60);
    check_history(hits);
    tap("ui_accept");
    CHECK(game->history().empty());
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

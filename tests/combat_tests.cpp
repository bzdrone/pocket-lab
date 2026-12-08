// Weapon, boost, and Town Sweep powerup tests.

#include <cmath>
#include <cstdio>
#include <limits>
#include <memory>
#include <string>
#include <string_view>

#include "engine/node2d.h"
#include "engine/scene_file.h"
#include "engine/scene_tree.h"
#include "features/vehicle_combat.h"
#include "game/common.h"
#include "game/scenes.h"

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

bool near(double a, double b, double eps = 1e-3) { return std::fabs(a - b) < eps; }

NodeRegistry make_registry() {
    NodeRegistry registry;
    register_engine_types(registry);
    register_common_types(registry);
    register_vehicle_combat_types(registry);
    register_town_sweep_types(registry);
    return registry;
}

Node* load_into(SceneTree& tree, const NodeRegistry& registry, std::string_view text) {
    SceneError error;
    std::unique_ptr<Node> root = load_scene(text, registry, "test", &error);
    if (!root) {
        std::printf("FAIL scene load: %s\n", error.to_string().c_str());
        ++g_failures;
        return nullptr;
    }
    Node* raw = root.get();
    tree.get_root()->add_child(std::move(root));
    return raw;
}

void step_ticks(SceneTree& tree, int ticks) {
    for (int i = 0; i < ticks; ++i) tree.step_physics();
}

int count_bullets(Node* node) {
    int count = node->get_name() == "Bullet" ? 1 : 0;
    for (int i = 0; i < node->get_child_count(); ++i) {
        count += count_bullets(node->get_child(i));
    }
    return count;
}

void test_weapon_mount_validation_and_refresh() {
    WeaponMount mount;
    mount.weapon.shot_interval = 0.4;
    mount.cooldown = 0.25;

    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    CHECK(!mount.apply_fire_rate_boost(0.0, 5.0));
    CHECK(!mount.apply_fire_rate_boost(-0.5, 5.0));
    CHECK(!mount.apply_fire_rate_boost(1.0, 5.0));
    CHECK(!mount.apply_fire_rate_boost(1.5, 5.0));
    CHECK(!mount.apply_fire_rate_boost(nan, 5.0));
    CHECK(!mount.apply_fire_rate_boost(inf, 5.0));
    CHECK(!mount.apply_fire_rate_boost(0.5, 0.0));
    CHECK(!mount.apply_fire_rate_boost(0.5, -2.0));
    CHECK(!mount.apply_fire_rate_boost(0.5, nan));
    CHECK(!mount.apply_fire_rate_boost(0.5, inf));
    CHECK(!mount.has_fire_rate_boost());
    CHECK(near(mount.get_shot_interval(), 0.4));
    CHECK(near(mount.cooldown, 0.25));

    // Valid boost speeds subsequent shots without cancelling active cooldown.
    CHECK(mount.apply_fire_rate_boost(0.5, 4.0));
    CHECK(mount.has_fire_rate_boost());
    CHECK(near(mount.get_shot_interval(), 0.2));
    CHECK(near(mount.cooldown, 0.25));
    CHECK(near(mount.fire_rate_remaining, 4.0));

    // Ticking advances both cooldown and remaining boost time.
    mount.tick(1.5);
    CHECK(near(mount.cooldown, 0.0));
    CHECK(near(mount.fire_rate_remaining, 2.5));

    // Re-applying refreshes remaining duration rather than stacking multipliers.
    CHECK(mount.apply_fire_rate_boost(0.5, 4.0));
    CHECK(near(mount.fire_rate_remaining, 4.0));
    CHECK(near(mount.get_shot_interval(), 0.2));

    // Expiring restores the base shot interval.
    mount.tick(4.0);
    CHECK(!mount.has_fire_rate_boost());
    CHECK(near(mount.fire_rate_remaining, 0.0));
    CHECK(near(mount.get_shot_interval(), 0.4));
}

void test_two_vehicles_keep_independent_weapon_state() {
    NodeRegistry registry = make_registry();
    SceneTree tree;
    Node* root = load_into(tree, registry, R"(
[scene format=1]
[node name="Root" type="Level"]
[node name="P1" type="Player" parent="."]
team = 0
[node name="C1" type="HumanController" parent="P1"]
[node name="Tank1" type="Tank" parent="P1"]
position = Vector2(100, 100)
reload = 0.4
[node name="S1" type="CollisionShape2D" parent="P1/Tank1"]
shape = Circle(18)

[node name="P2" type="Player" parent="."]
team = 0
[node name="C2" type="HumanController" parent="P2"]
[node name="Tank2" type="Tank" parent="P2"]
position = Vector2(200, 100)
reload = 0.4
[node name="S2" type="CollisionShape2D" parent="P2/Tank2"]
shape = Circle(18)
)");
    if (!root) return;

    auto* tank1 = as_controlled_vehicle(root->get_node("P1/Tank1"));
    auto* tank2 = as_controlled_vehicle(root->get_node("P2/Tank2"));
    CHECK(tank1 != nullptr && tank2 != nullptr);
    if (!tank1 || !tank2) return;

    CHECK(tank1->apply_fire_rate_boost(0.5, 5.0));
    CHECK(tank1->has_fire_rate_boost());
    CHECK(!tank2->has_fire_rate_boost());
    CHECK(near(tank1->get_shot_interval(), 0.2));
    CHECK(near(tank2->get_shot_interval(), 0.4));
}

void test_rapid_fire_speeds_subsequent_shots_without_cancelling_cooldown() {
    NodeRegistry registry = make_registry();
    SceneTree tree;
    Node* root = load_into(tree, registry, R"(
[scene format=1]
[node name="Root" type="Level"]
[node name="You" type="Player" parent="."]
team = 0
[node name="Controller" type="HumanController" parent="You"]
[node name="Tank" type="Tank" parent="You"]
position = Vector2(100, 100)
reload = 0.4
shell_damage = 3
[node name="S" type="CollisionShape2D" parent="You/Tank"]
shape = Circle(18)
)");
    if (!root) return;

    auto* tank = as_controlled_vehicle(root->get_node("You/Tank"));
    CHECK(tank != nullptr);
    if (!tank) return;

    // Fire shot 1.
    tree.input().press("fire");
    step_ticks(tree, 1);
    CHECK(count_bullets(root) == 1);
    CHECK(near(tank->get_weapon_cooldown(), 0.4));

    // Apply rapid-fire boost mid-cooldown: must not fire or shorten the active cooldown.
    step_ticks(tree, 6);  // 0.1s elapsed; ~0.3s remaining on shot 1's cooldown
    const double cooldown_before = tank->get_weapon_cooldown();
    CHECK(tank->apply_fire_rate_boost(0.5, 0.7));
    CHECK(count_bullets(root) == 1);
    CHECK(near(tank->get_weapon_cooldown(), cooldown_before));
    CHECK(tank->get_weapon().shell_damage == 3);
    CHECK(tank->get_weapon().id == "tank_cannon");

    // Step 0.15s more: still inside original 0.4s cooldown, so shot 2 has not fired yet.
    step_ticks(tree, 9);
    CHECK(count_bullets(root) == 1);

    // Step to finish the original 0.4s cooldown (total 24 ticks = 0.4s after shot 1):
    // shot 2 fires and gets the boosted 0.2s cooldown.
    step_ticks(tree, 9);
    CHECK(count_bullets(root) == 2);
    CHECK(near(tank->get_weapon_cooldown(), 0.2));

    // Shot 3 fires after 0.2s (12 ticks), proving rapid cadence.
    // (Shot 1 expires at shell_life = 0.6s = 36 ticks, so check cooldown transition directly.)
    step_ticks(tree, 11);
    CHECK(tank->get_weapon_cooldown() > 0.0 && tank->get_weapon_cooldown() < 0.03);
    step_ticks(tree, 1);
    CHECK(near(tank->get_weapon_cooldown(), 0.2));
    CHECK(count_bullets(root) == 2);  // shot 2 and shot 3 in flight (shot 1 expired at 0.6s)

    // Let the 0.7s boost expire, then check base 0.4s cadence returns.
    tree.input().release("fire");
    step_ticks(tree, 30);
    CHECK(!tank->has_fire_rate_boost());
    CHECK(near(tank->get_shot_interval(), 0.4));

    tree.input().press("fire");
    step_ticks(tree, 1);
    CHECK(near(tank->get_weapon_cooldown(), 0.4));
}

void test_powerup_collection_refresh_and_hud_timer() {
    NodeRegistry registry = make_registry();
    SceneTree tree;
    Node* root = load_into(tree, registry, R"(
[scene format=1]
[node name="Root" type="Level"]
[node name="Match" type="Match" parent="."]
[node name="PowerupStatus" type="PowerupStatus" parent="."]
[node name="You" type="Player" parent="."]
team = 0
[node name="Controller" type="HumanController" parent="You"]
[node name="Tank" type="Tank" parent="You"]
position = Vector2(100, 100)
reload = 0.4
[node name="S" type="CollisionShape2D" parent="You/Tank"]
shape = Circle(18)

[node name="Boost1" type="Powerup" parent="."]
position = Vector2(100, 100)
kind = "rapid_fire"
interval_multiplier = 0.5
duration = 4.0

[node name="Boost2" type="Powerup" parent="."]
position = Vector2(260, 100)
kind = "rapid_fire"
interval_multiplier = 0.5
duration = 4.0
)");
    if (!root) return;

    auto* tank = as_controlled_vehicle(root->get_node("You/Tank"));
    auto statuses = find_hud_status(&tree);
    CHECK(tank != nullptr && statuses.size() == 1);
    if (!tank || statuses.empty()) return;

    CHECK(statuses[0]->hud_text().empty());

    // Tick 1: Tank overlaps Boost1, collects it once, and Boost1 frees itself.
    step_ticks(tree, 1);
    CHECK(root->get_node("Boost1") == nullptr);
    CHECK(tank->has_fire_rate_boost());
    CHECK(near(tank->get_shot_interval(), 0.2));
    CHECK(near(tank->get_fire_rate_boost_remaining(), 4.0, 0.02));
    CHECK(statuses[0]->hud_text() == "RAPID 4.0S");

    // Advance 1.5s (90 ticks): HUD timer matches simulation timer.
    step_ticks(tree, 90);
    CHECK(near(tank->get_fire_rate_boost_remaining(), 2.5, 0.03));
    CHECK(statuses[0]->hud_text() == "RAPID 2.5S");

    // Move tank onto Boost2: refreshes timer to 4.0s without stacking speed.
    tank->position = {260, 100};
    step_ticks(tree, 1);
    CHECK(root->get_node("Boost2") == nullptr);
    CHECK(near(tank->get_fire_rate_boost_remaining(), 4.0, 0.02));
    CHECK(near(tank->get_shot_interval(), 0.2));
    CHECK(statuses[0]->hud_text() == "RAPID 4.0S");

    // Advance 4.1s (246 ticks): boost expires and HUD clears.
    step_ticks(tree, 246);
    CHECK(!tank->has_fire_rate_boost());
    CHECK(near(tank->get_shot_interval(), 0.4));
    CHECK(statuses[0]->hud_text().empty());
}

void test_powerup_uncollected_expiry_and_ineligible_enemy() {
    NodeRegistry registry = make_registry();
    SceneTree tree;
    Node* root = load_into(tree, registry, R"(
[scene format=1]
[node name="Root" type="Level"]
[node name="Match" type="Match" parent="."]
[node name="Bot" type="Player" parent="."]
team = 1
[node name="Body" type="Enemy" parent="Bot"]
position = Vector2(100, 100)
reload = 1.0
[node name="S" type="CollisionShape2D" parent="Bot/Body"]
shape = Circle(14)

[node name="Boost" type="Powerup" parent="."]
position = Vector2(100, 100)
kind = "rapid_fire"
interval_multiplier = 0.5
duration = 5.0
lifetime = 0.5
)");
    if (!root) return;

    auto* enemy = as_controlled_vehicle(root->get_node("Bot/Body"));
    CHECK(enemy != nullptr);
    if (!enemy) return;

    // Enemy overlaps the powerup: ineligible, so enemy gets no boost and powerup stays.
    step_ticks(tree, 10);
    CHECK(!enemy->has_fire_rate_boost());
    CHECK(near(enemy->get_shot_interval(), 1.0));
    CHECK(root->get_node("Boost") != nullptr);

    // After 0.5s total (30+ ticks), the powerup despawns with no effect on anyone.
    step_ticks(tree, 25);
    CHECK(root->get_node("Boost") == nullptr);
    CHECK(!enemy->has_fire_rate_boost());
}

void test_powerup_rejects_invalid_scene_properties() {
    NodeRegistry registry = make_registry();
    SceneError error;

    const char* bad_scenes[] = {
        "[scene format=1]\n[node name=\"P\" type=\"Powerup\"]\nkind = \"laser\"\n",
        "[scene format=1]\n[node name=\"P\" type=\"Powerup\"]\ninterval_multiplier = 1.0\n",
        "[scene format=1]\n[node name=\"P\" type=\"Powerup\"]\ninterval_multiplier = 0.0\n",
        "[scene format=1]\n[node name=\"P\" type=\"Powerup\"]\nduration = 0.0\n",
        "[scene format=1]\n[node name=\"P\" type=\"Powerup\"]\nlifetime = -1.0\n",
    };
    for (const char* text : bad_scenes) {
        CHECK(load_scene(text, registry, "bad", &error) == nullptr);
    }
}

void test_boost_clears_on_tank_respawn() {
    NodeRegistry registry = make_registry();
    SceneTree tree;
    Node* root = load_into(tree, registry, R"(
[scene format=1]
[node name="Root" type="Level"]
[node name="Events" type="Events" parent="."]
[node name="Match" type="Match" parent="."]
[node name="Lives" type="Lives" parent="."]
lives = 3

[node name="You" type="Player" parent="."]
team = 0
[node name="Tank" type="Tank" parent="You"]
position = Vector2(100, 100)
max_health = 20
reload = 0.4
[node name="S" type="CollisionShape2D" parent="You/Tank"]
shape = Circle(18)

[node name="Rammer" type="Player" parent="."]
team = 1
[node name="Body" type="Enemy" parent="Rammer"]
position = Vector2(100, 100)
contact_damage = 50
[node name="S" type="CollisionShape2D" parent="Rammer/Body"]
shape = Circle(14)
[node name="Hitbox" type="Area2D" parent="Rammer/Body"]
collision_layer = 0
[node name="HS" type="CollisionShape2D" parent="Rammer/Body/Hitbox"]
shape = Circle(16)
)");
    if (!root) return;

    auto* tank = as_controlled_vehicle(root->get_node("You/Tank"));
    Lives* lives = find_lives(&tree);
    CHECK(tank != nullptr && lives != nullptr);
    if (!tank || !lives) return;

    CHECK(tank->apply_fire_rate_boost(0.5, 8.0));
    CHECK(tank->has_fire_rate_boost());

    // On the physics tick, the enemy hitbox overlaps the tank and deals lethal contact damage.
    step_ticks(tree, 1);
    CHECK(lives->lives == 2);
    CHECK(!tank->has_fire_rate_boost());
    CHECK(near(tank->get_fire_rate_boost_remaining(), 0.0));
    CHECK(near(tank->get_shot_interval(), 0.4));
}

void test_weapon_id_attributed_on_kill() {
    NodeRegistry registry = make_registry();
    SceneTree tree;
    Node* root = load_into(tree, registry, R"(
[scene format=1]
[node name="Root" type="Level"]
[node name="Events" type="Events" parent="."]
[node name="Match" type="Match" parent="."]

[node name="You" type="Player" parent="."]
team = 0
[node name="Controller" type="HumanController" parent="You"]
[node name="Tank" type="Tank" parent="You"]
position = Vector2(100, 100)
heading_degrees = 0
reload = 0.4
shell_damage = 2
[node name="S" type="CollisionShape2D" parent="You/Tank"]
shape = Circle(18)

[node name="Target" type="Player" parent="."]
team = 1
[node name="Body" type="Enemy" parent="Target"]
position = Vector2(180, 100)
max_health = 2
[node name="S" type="CollisionShape2D" parent="Target/Body"]
shape = Circle(14)
)");
    if (!root) return;

    UnitDestroyed captured{};
    bool saw_destroy = false;
    Events* events = find_events(&tree);
    CHECK(events != nullptr);
    if (!events) return;
    events->unit_destroyed.connect([&](const UnitDestroyed& e) {
        captured = e;
        saw_destroy = true;
    });

    tree.input().press("fire");
    step_ticks(tree, 15);
    CHECK(saw_destroy);
    CHECK(captured.cause == "shell");
    CHECK(captured.weapon_id == "tank_cannon");
    CHECK(captured.attacker_team == 0);
}

}  // namespace

int main() {
    test_weapon_mount_validation_and_refresh();
    test_two_vehicles_keep_independent_weapon_state();
    test_rapid_fire_speeds_subsequent_shots_without_cancelling_cooldown();
    test_powerup_collection_refresh_and_hud_timer();
    test_powerup_uncollected_expiry_and_ineligible_enemy();
    test_powerup_rejects_invalid_scene_properties();
    test_boost_clears_on_tank_respawn();
    test_weapon_id_attributed_on_kill();

    if (g_failures > 0) {
        std::printf("%d combat test failure(s)\n", g_failures);
        return 1;
    }
    std::printf("all combat tests passed\n");
    return 0;
}

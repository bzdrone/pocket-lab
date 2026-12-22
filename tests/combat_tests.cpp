// Weapon, boost, and Town Sweep powerup tests.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "engine/net/connection.h"
#include "engine/net/virtual_connection.h"
#include "engine/node2d.h"
#include "engine/online/credential.h"
#include "engine/online/local_ip.h"
#include "engine/online/online_account.h"
#include "engine/online/server_session.h"
#include "engine/scene_file.h"
#include "engine/scene_tree.h"
#include "engine/sprite_2d.h"
#include "features/navigation.h"
#include "features/vehicle_combat.h"
#include "game/common.h"
#include "game/scenes.h"
#include "game/town_net.h"
#include "game/town_session.h"
#include "engine/trace.h"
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
        "[scene format=1]\n[node name=\"P\" type=\"Powerup\"]\nprojectile_count = 0\n",
        "[scene format=1]\n[node name=\"P\" type=\"Powerup\"]\nspread_degrees = -5\n",
        "[scene format=1]\n[node name=\"P\" type=\"Powerup\"]\nspread_degrees = 360\n",
        "[scene format=1]\n[node name=\"P\" type=\"Powerup\"]\nheal_amount = 0\n",
        "[scene format=1]\n[node name=\"P\" type=\"Powerup\"]\nheal_amount = -10\n",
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

void collect_bullets(Node* node, std::vector<Node2D*>& out) {
    if (node->get_name() == "Bullet") {
        if (Node2D* b = node->as_node2d()) out.push_back(b);
    }
    for (int i = 0; i < node->get_child_count(); ++i) collect_bullets(node->get_child(i), out);
}

void test_temporary_weapon_validation_and_restore() {
    WeaponMount mount;
    mount.weapon.id = "base_cannon";
    mount.weapon.shot_interval = 0.4;
    mount.cooldown = 0.25;

    Weapon valid = mount.weapon;
    valid.id = "triple_cannon";
    valid.projectile_count = 3;
    valid.spread_degrees = 18.0f;

    const double nan = std::numeric_limits<double>::quiet_NaN();
    const real_t fnan = std::numeric_limits<real_t>::quiet_NaN();

    Weapon bad = valid;
    bad.id.clear();
    CHECK(!mount.equip_temporary_weapon(bad, 4.0));
    bad = valid;
    bad.shot_interval = 0.0;
    CHECK(!mount.equip_temporary_weapon(bad, 4.0));
    bad = valid;
    bad.shell_speed = -10.0f;
    CHECK(!mount.equip_temporary_weapon(bad, 4.0));
    bad = valid;
    bad.shell_life = 0.0;
    CHECK(!mount.equip_temporary_weapon(bad, 4.0));
    bad = valid;
    bad.shell_damage = 0;
    CHECK(!mount.equip_temporary_weapon(bad, 4.0));
    bad = valid;
    bad.projectile_count = 0;
    CHECK(!mount.equip_temporary_weapon(bad, 4.0));
    bad = valid;
    bad.spread_degrees = -1.0f;
    CHECK(!mount.equip_temporary_weapon(bad, 4.0));
    bad = valid;
    bad.spread_degrees = 360.0f;
    CHECK(!mount.equip_temporary_weapon(bad, 4.0));
    bad = valid;
    bad.spread_degrees = fnan;
    CHECK(!mount.equip_temporary_weapon(bad, 4.0));
    CHECK(!mount.equip_temporary_weapon(valid, 0.0));
    CHECK(!mount.equip_temporary_weapon(valid, nan));
    CHECK(!mount.has_temporary_weapon());
    CHECK(mount.get_active_weapon().id == "base_cannon");
    CHECK(near(mount.cooldown, 0.25));

    // Equipping switches active weapon without clearing active cooldown.
    CHECK(mount.equip_temporary_weapon(valid, 2.0));
    CHECK(mount.has_temporary_weapon());
    CHECK(mount.get_active_weapon().id == "triple_cannon");
    CHECK(near(mount.cooldown, 0.25));

    // Expiry restores base weapon and preserves an in-progress cooldown.
    mount.tick(1.5);
    CHECK(mount.has_temporary_weapon());
    mount.cooldown = 0.65;
    mount.tick(0.5);
    CHECK(!mount.has_temporary_weapon());
    CHECK(mount.get_active_weapon().id == "base_cannon");
    CHECK(near(mount.cooldown, 0.15));
}

void test_triple_shot_fires_symmetric_spread_and_restores() {
    NodeRegistry registry = make_registry();
    SceneTree tree;
    Node* root = load_into(tree, registry, R"(
[scene format=1]
[node name="Root" type="Level"]
[node name="Match" type="Match" parent="."]

[node name="You" type="Player" parent="."]
team = 0
[node name="Controller" type="HumanController" parent="You"]
[node name="Tank" type="Tank" parent="You"]
position = Vector2(100, 200)
heading_degrees = 0
reload = 0.4
[node name="S" type="CollisionShape2D" parent="You/Tank"]
shape = Circle(18)

[node name="Triple" type="Powerup" parent="."]
position = Vector2(100, 200)
kind = "triple_shot"
projectile_count = 3
spread_degrees = 20
duration = 0.8
)");
    if (!root) return;

    auto* tank = as_controlled_vehicle(root->get_node("You/Tank"));
    CHECK(tank != nullptr);
    if (!tank) return;

    // Collect triple shot powerup without firing on tick 1.
    step_ticks(tree, 1);
    CHECK(root->get_node("Triple") == nullptr);
    CHECK(tank->has_temporary_weapon());
    CHECK(tank->get_weapon().id == "triple_cannon");
    CHECK(tank->get_weapon().projectile_count == 3);

    // Fire one spread burst, then let the 3 shells travel for 0.1s (6 ticks).
    tree.input().press("fire");
    step_ticks(tree, 1);
    tree.input().release("fire");
    CHECK(count_bullets(root) == 3);

    step_ticks(tree, 6);
    std::vector<Node2D*> bullets;
    collect_bullets(root, bullets);
    CHECK(bullets.size() == 3);
    if (bullets.size() == 3) {
        std::sort(bullets.begin(), bullets.end(),
                  [](const Node2D* a, const Node2D* b) { return a->position.y < b->position.y; });
        const real_t dy_top = bullets[0]->position.y - 200.0f;
        const real_t dy_mid = bullets[1]->position.y - 200.0f;
        const real_t dy_bot = bullets[2]->position.y - 200.0f;
        CHECK(dy_top < -8.0f);
        CHECK(near(dy_mid, 0.0, 1e-2));
        CHECK(dy_bot > 8.0f);
        CHECK(near(dy_top + dy_bot, 0.0, 1e-2));
        CHECK(near(bullets[0]->position.x, bullets[2]->position.x, 1e-2));
        CHECK(bullets[1]->position.x > bullets[0]->position.x);  // center travels purely along +x
    }

    // Wait for both the 0.8s duration and the bullets' 0.6s life to finish.
    step_ticks(tree, 50);
    CHECK(!tank->has_temporary_weapon());
    CHECK(tank->get_weapon().id == "tank_cannon");
    CHECK(count_bullets(root) == 0);

    // Firing after restore emits a single shell again.
    tree.input().press("fire");
    step_ticks(tree, 1);
    CHECK(count_bullets(root) == 1);
}

void test_late_shot_keeps_original_weapon_id_after_expiry() {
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
shell_damage = 1
[node name="S" type="CollisionShape2D" parent="You/Tank"]
shape = Circle(18)

[node name="Target" type="Player" parent="."]
team = 1
[node name="Body" type="Enemy" parent="Target"]
position = Vector2(260, 100)
max_health = 1
[node name="S" type="CollisionShape2D" parent="Target/Body"]
shape = Circle(14)
)");
    if (!root) return;

    auto* tank = as_controlled_vehicle(root->get_node("You/Tank"));
    Events* events = find_events(&tree);
    CHECK(tank != nullptr && events != nullptr);
    if (!tank || !events) return;

    UnitDestroyed captured{};
    bool saw_destroy = false;
    events->unit_destroyed.connect([&](const UnitDestroyed& e) {
        captured = e;
        saw_destroy = true;
    });

    // Equip a short-lived triple cannon, fire immediately, then let it expire mid-flight.
    Weapon triple = tank->get_base_weapon();
    triple.id = "triple_cannon";
    triple.projectile_count = 3;
    triple.spread_degrees = 18.0f;
    CHECK(tank->equip_temporary_weapon(triple, 0.05));

    tree.input().press("fire");
    step_ticks(tree, 1);
    tree.input().release("fire");
    CHECK(count_bullets(root) == 3);

    // After 4 more ticks (~0.08s total), triple cannon has reverted to tank_cannon while shells fly.
    step_ticks(tree, 4);
    CHECK(!tank->has_temporary_weapon());
    CHECK(tank->get_weapon().id == "tank_cannon");
    CHECK(!saw_destroy);

    // When the center shell reaches the enemy, attribution must still name triple_cannon.
    step_ticks(tree, 20);
    CHECK(saw_destroy);
    CHECK(captured.cause == "shell");
    CHECK(captured.weapon_id == "triple_cannon");
    CHECK(captured.attacker_team == 0);
}

void test_rapid_fire_and_triple_shot_compose_and_clear_on_respawn() {
    NodeRegistry registry = make_registry();
    SceneTree tree;
    Node* root = load_into(tree, registry, R"(
[scene format=1]
[node name="Root" type="Level"]
[node name="Events" type="Events" parent="."]
[node name="Match" type="Match" parent="."]
[node name="Lives" type="Lives" parent="."]
lives = 3
[node name="PowerupStatus" type="PowerupStatus" parent="."]

[node name="You" type="Player" parent="."]
team = 0
[node name="Controller" type="HumanController" parent="You"]
[node name="Tank" type="Tank" parent="You"]
position = Vector2(100, 100)
max_health = 20
reload = 0.4
[node name="S" type="CollisionShape2D" parent="You/Tank"]
shape = Circle(18)

[node name="Rapid" type="Powerup" parent="."]
position = Vector2(100, 100)
kind = "rapid_fire"
interval_multiplier = 0.5
duration = 4.0

[node name="Triple" type="Powerup" parent="."]
position = Vector2(100, 100)
kind = "triple_shot"
projectile_count = 3
spread_degrees = 18
duration = 6.0

[node name="Rammer" type="Player" parent="."]
team = 1
[node name="Body" type="Enemy" parent="Rammer"]
position = Vector2(400, 100)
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
    auto* rammer = as_controlled_vehicle(root->get_node("Rammer/Body"));
    auto statuses = find_hud_status(&tree);
    Lives* lives = find_lives(&tree);
    CHECK(tank != nullptr && rammer != nullptr && statuses.size() == 1 && lives != nullptr);
    if (!tank || !rammer || statuses.empty() || !lives) return;

    // Collect both powerups on tick 1: fire-rate boost applies to the equipped triple cannon.
    step_ticks(tree, 1);
    CHECK(tank->has_fire_rate_boost());
    CHECK(tank->has_temporary_weapon());
    CHECK(tank->get_weapon().id == "triple_cannon");
    CHECK(near(tank->get_shot_interval(), 0.2));
    CHECK(statuses[0]->hud_text() == "RAPID 4.0S  TRIPLE 6.0S");
    CHECK(statuses[0]->summary_text() == "rapid 4.0s, triple 6.0s");

    // Firing produces 3 shells with the boosted 0.2s cooldown.
    tree.input().press("fire");
    step_ticks(tree, 1);
    tree.input().release("fire");
    CHECK(count_bullets(root) == 3);
    CHECK(near(tank->get_weapon_cooldown(), 0.2));

    // Lethal ram clears both rapid fire and triple shot and empties the HUD status.
    rammer->position = tank->position;
    step_ticks(tree, 1);
    CHECK(lives->lives == 2);
    CHECK(!tank->has_fire_rate_boost());
    CHECK(!tank->has_temporary_weapon());
    CHECK(tank->get_weapon().id == "tank_cannon");
    CHECK(near(tank->get_shot_interval(), 0.4));
    CHECK(statuses[0]->hud_text().empty());
}

void test_repair_powerup_heals_clamps_and_skips_full_health() {
    NodeRegistry registry = make_registry();
    SceneTree tree;
    Node* root = load_into(tree, registry, R"(
[scene format=1]
[node name="Root" type="Level"]
[node name="Events" type="Events" parent="."]
[node name="Match" type="Match" parent="."]
[node name="PlayerHealth" type="PlayerHealth" parent="."]

[node name="You" type="Player" parent="."]
team = 0
[node name="Tank" type="Tank" parent="You"]
position = Vector2(100, 100)
max_health = 100
[node name="S" type="CollisionShape2D" parent="You/Tank"]
shape = Circle(18)

[node name="Repair" type="Powerup" parent="."]
position = Vector2(100, 100)
kind = "repair"
heal_amount = 40

[node name="Rammer" type="Player" parent="."]
team = 1
[node name="Body" type="Enemy" parent="Rammer"]
position = Vector2(300, 100)
max_health = 4
contact_damage = 60
[node name="S" type="CollisionShape2D" parent="Rammer/Body"]
shape = Circle(14)
[node name="Hitbox" type="Area2D" parent="Rammer/Body"]
collision_layer = 0
[node name="HS" type="CollisionShape2D" parent="Rammer/Body/Hitbox"]
shape = Circle(16)
)");
    if (!root) return;

    auto* tank = as_controlled_vehicle(root->get_node("You/Tank"));
    auto* rammer = as_controlled_vehicle(root->get_node("Rammer/Body"));
    PlayerHealth* hud_health = find_player_health(&tree);
    CHECK(tank != nullptr && rammer != nullptr && hud_health != nullptr);
    if (!tank || !rammer || !hud_health) return;

    // At full health, driving over Repair leaves it on the street.
    step_ticks(tree, 1);
    CHECK(tank->get_health() == 100);
    CHECK(hud_health->health == 100);
    CHECK(root->get_node("Repair") != nullptr);

    // Move tank away, take 60 contact damage from rammer, then return to Repair.
    tank->position = {300, 100};
    step_ticks(tree, 1);
    CHECK(tank->get_health() == 40);
    CHECK(hud_health->health == 40);

    // Enemy overlapping Repair cannot collect it.
    rammer->position = {100, 100};
    step_ticks(tree, 1);
    CHECK(root->get_node("Repair") != nullptr);

    // Damaged tank collects Repair: heals +40 to 80 and updates PlayerHealth.
    rammer->position = {400, 100};
    tank->position = {100, 100};
    step_ticks(tree, 1);
    CHECK(root->get_node("Repair") == nullptr);
    CHECK(tank->get_health() == 80);
    CHECK(hud_health->health == 80);

    // Direct heal clamps at max_health and rejects non-positive amounts.
    CHECK(tank->heal(0) == 0);
    CHECK(tank->heal(-15) == 0);
    CHECK(tank->heal(50) == 20);
    CHECK(tank->get_health() == 100);
    CHECK(hud_health->health == 100);
    CHECK(tank->heal(10) == 0);
}

// Test-only controller issuing a fixed destination order through the kit.
class DirectOrderController : public BotVehicleController {
public:
    DirectOrderController() : BotVehicleController("DirectOrderController") {}

protected:
    bool _set(std::string_view key, const Value& value) override {
        if (key == "dest") return value.get(&dest_);
        return BotVehicleController::_set(key, value);
    }

    MoveOrder choose_move_order(const ControlledVehicle& vehicle, MoveStatus last_status) override {
        (void)vehicle;
        (void)last_status;
        return {dest_, true, 0.0};
    }

private:
    Vec2 dest_;
};

void test_town_sweep_bot_navigates_around_blocks_without_wall_hits() {
    NodeRegistry registry = make_registry();
    SceneTree tree;
    Node* root = load_into(tree, registry, R"(
[scene format=1]
[node name="Level" type="Level"]
[node name="Events" type="Events" parent="."]
[node name="Match" type="Match" parent="."]
[node name="Streets" type="Streets" parent="."]
[node name="Block1" type="Block" parent="."]
position = Vector2(120, 100)
size = Vector2(88, 72)
[node name="Block2" type="Block" parent="."]
position = Vector2(280, 100)
size = Vector2(88, 72)
[node name="Block5" type="Block" parent="."]
position = Vector2(120, 240)
size = Vector2(88, 72)
[node name="Block6" type="Block" parent="."]
position = Vector2(280, 240)
size = Vector2(88, 72)
[node name="Block8" type="Block" parent="."]
position = Vector2(120, 380)
size = Vector2(88, 72)
[node name="Block9" type="Block" parent="."]
position = Vector2(280, 380)
size = Vector2(88, 72)
[node name="You" type="Player" parent="."]
team = 0
[node name="Tank" type="Tank" parent="You"]
position = Vector2(360, 448)
heading_degrees = -90
max_health = 1000
[node name="CollisionShape2D" type="CollisionShape2D" parent="You/Tank"]
shape = Circle(18)
[node name="Attacker" type="Player" parent="."]
team = 1
[node name="Controller" type="BotController" parent="Attacker"]
role = "intercept"
fire_range = 10
[node name="Body" type="Enemy" parent="Attacker"]
position = Vector2(40, 170)
heading_degrees = 0
speed = 100
max_health = 10
[node name="CollisionShape2D" type="CollisionShape2D" parent="Attacker/Body"]
shape = Circle(12)
)");
    if (!root) return;

    auto* bot_body = static_cast<CharacterBody2D*>(root->get_node("Attacker/Body"));
    CHECK(bot_body != nullptr);
    if (!bot_body) return;

    bool hit_wall = false;
    bool reached_player = false;
    for (int tick = 0; tick < 600; ++tick) {
        tree.step_physics();
        for (const auto& col : bot_body->get_slide_collisions()) {
            if (col.collider && col.collider->get_name().rfind("Block", 0) == 0) hit_wall = true;
        }
        if ((bot_body->position - Vec2{360, 448}).length() <= 24.0f) {
            reached_player = true;
            break;
        }
    }
    CHECK(!hit_wall);
    CHECK(reached_player);
}

// A tank whose gun is fixed waits in a side street while an enemy drives by
// along the next one: it points at the crossing before the enemy can be
// seen, and hits it there.
void test_fixed_gun_bot_waits_for_an_enemy_to_cross() {
    NodeRegistry registry = make_registry();
    registry.add<DirectOrderController>("DirectOrderController");
    SceneTree tree;
    Node* root = load_into(tree, registry, R"(
[scene format=1]
[node name="Level" type="Level"]
[node name="Events" type="Events" parent="."]
[node name="Match" type="Match" parent="."]
[node name="Streets" type="Streets" parent="."]
[node name="Block1" type="Block" parent="."]
position = Vector2(120, 100)
size = Vector2(88, 72)
[node name="Block2" type="Block" parent="."]
position = Vector2(280, 100)
size = Vector2(88, 72)
[node name="You" type="Player" parent="."]
team = 0
[node name="Controller" type="DirectOrderController" parent="You"]
dest = Vector2(200, 32)
fixed_gun = true
[node name="Tank" type="Tank" parent="You"]
position = Vector2(200, 32)
heading_degrees = 0
[node name="CollisionShape2D" type="CollisionShape2D" parent="You/Tank"]
shape = Circle(18)
[node name="Attacker" type="Player" parent="."]
team = 1
[node name="Controller" type="DirectOrderController" parent="Attacker"]
dest = Vector2(680, 170)
fire_range = 1
[node name="Body" type="Enemy" parent="Attacker"]
position = Vector2(40, 170)
heading_degrees = 0
speed = 100
max_health = 2
[node name="CollisionShape2D" type="CollisionShape2D" parent="Attacker/Body"]
shape = Circle(12)
)");
    if (!root) return;
    const auto* tank = as_controlled_vehicle(root->get_node("You/Tank"));
    CHECK(tank != nullptr);
    if (!tank) return;
    bool seen = false;
    bool ready = false;
    bool hit = false;
    for (int tick = 0; tick < 240 && !hit; ++tick) {
        tree.step_physics();
        const auto* enemy = as_controlled_vehicle(root->get_node("Attacker/Body"));
        if (enemy && !seen && tree.physics_space().is_path_clear(tank->position, enemy->position, 3, kLayerWorld)) {
            seen = true;
            // Down the side street, give or take where they will meet.
            ready = std::fabs(tank->shown(tank->heading) - 3.14159265f / 2) < 0.3f;
        }
        hit = !enemy || enemy->get_health() < enemy->get_max_health();
    }
    CHECK(seen && ready);
    CHECK(hit);
    CHECK((tank->position - Vec2{200, 32}).length() < 1);
}

// --autoplay plays the tour through the player's keys, and starts another.
void test_town_autoplay(const char* resources) {
    NodeRegistry registry = make_registry();
    SceneTree tree;
    tree.registry = &registry;
    tree.res_root = resources;
    tree.autoplay = true;
    SceneError error;
    CHECK(tree.change_scene_now("res://scenes/townsweep.scene", &error));
    size_t furthest = 0;
    int tours = 0;
    bool over = false;
    for (int frame = 0; frame < 15 * 60 * 60 && (tours < 1 || furthest < 2); ++frame) {
        tree.advance(1.0 / 60.0);
        const Match* match = find_match(&tree);
        if (!match) continue;
        furthest = std::max(furthest, town_index(tree));
        const bool ended = !match->is_playing() && match->auto_reload;
        if (over && match->is_playing()) ++tours;
        over = ended || (over && !match->is_playing());
    }
    CHECK(furthest == 2);
    CHECK(tours >= 1);
}

void test_town_sweep_friendly_bots_do_not_deadlock_head_on() {
    NodeRegistry registry = make_registry();
    registry.add<DirectOrderController>("DirectOrderController");
    SceneTree tree;
    Node* root = load_into(tree, registry, R"(
[scene format=1]
[node name="Level" type="Level"]
[node name="Events" type="Events" parent="."]
[node name="Match" type="Match" parent="."]
[node name="Streets" type="Streets" parent="."]
[node name="Block1" type="Block" parent="."]
position = Vector2(120, 100)
size = Vector2(88, 72)
[node name="Block2" type="Block" parent="."]
position = Vector2(280, 100)
size = Vector2(88, 72)
[node name="Block3" type="Block" parent="."]
position = Vector2(440, 100)
size = Vector2(88, 72)
[node name="Block5" type="Block" parent="."]
position = Vector2(120, 240)
size = Vector2(88, 72)
[node name="Block6" type="Block" parent="."]
position = Vector2(280, 240)
size = Vector2(88, 72)
[node name="Block7" type="Block" parent="."]
position = Vector2(600, 240)
size = Vector2(88, 72)
[node name="P1" type="Player" parent="."]
team = 1
[node name="Controller" type="DirectOrderController" parent="P1"]
dest = Vector2(520, 170)
[node name="Body" type="Enemy" parent="P1"]
position = Vector2(200, 170)
heading_degrees = 0
speed = 100
max_health = 10
[node name="CollisionShape2D" type="CollisionShape2D" parent="P1/Body"]
shape = Circle(12)
[node name="P2" type="Player" parent="."]
team = 1
[node name="Controller" type="DirectOrderController" parent="P2"]
dest = Vector2(40, 170)
[node name="Body" type="Enemy" parent="P2"]
position = Vector2(360, 170)
heading_degrees = 180
speed = 100
max_health = 10
[node name="CollisionShape2D" type="CollisionShape2D" parent="P2/Body"]
shape = Circle(12)
)");
    if (!root) return;

    auto* b1 = static_cast<Node2D*>(root->get_node("P1/Body"));
    auto* b2 = static_cast<Node2D*>(root->get_node("P2/Body"));
    CHECK(b1 != nullptr && b2 != nullptr);
    if (!b1 || !b2) return;

    bool b1_arrived = false;
    bool b2_arrived = false;
    for (int tick = 0; tick < 900; ++tick) {
        tree.step_physics();
        if ((b1->position - Vec2{520, 170}).length() <= 16.0f) b1_arrived = true;
        if ((b2->position - Vec2{40, 170}).length() <= 16.0f) b2_arrived = true;
        if (b1_arrived && b2_arrived) break;
    }
    CHECK(b1_arrived);
    CHECK(b2_arrived);
}

void test_bot_without_nav_map_drives_direct_to_opponent() {
    NodeRegistry registry = make_registry();
    SceneTree tree;
    Node* root = load_into(tree, registry, R"(
[scene format=1]
[node name="Level" type="Level"]
[node name="Events" type="Events" parent="."]
[node name="Match" type="Match" parent="."]
[node name="You" type="Player" parent="."]
team = 0
[node name="Tank" type="Tank" parent="You"]
position = Vector2(340, 240)
heading_degrees = 180
max_health = 100
[node name="CollisionShape2D" type="CollisionShape2D" parent="You/Tank"]
shape = Circle(18)
[node name="Attacker" type="Player" parent="."]
team = 1
[node name="Controller" type="BotController" parent="Attacker"]
fire_range = 240
[node name="Body" type="Enemy" parent="Attacker"]
position = Vector2(60, 240)
heading_degrees = 0
speed = 100
reload = 1.0
[node name="CollisionShape2D" type="CollisionShape2D" parent="Attacker/Body"]
shape = Circle(12)
)");
    if (!root) return;

    auto* bot = static_cast<Node2D*>(root->get_node("Attacker/Body"));
    CHECK(bot != nullptr);
    if (!bot) return;
    const real_t start_x = bot->position.x;
    step_ticks(tree, 120);
    CHECK(bot->position.x > start_x + 100.0f);
    CHECK(near(bot->position.y, 240.0f, 2.0f));
}

struct HudRecordingCanvas : Canvas {
    std::vector<std::string> texts;

protected:
    void backend_fill_rect(Vec2, Vec2, Color) override {}
    void backend_line(Vec2, Vec2, Color) override {}
    void backend_fill_convex(const Vec2*, int, Color) override {}
    void backend_text(Vec2, std::string_view text, Color, int) override {
        texts.emplace_back(text);
    }
};

bool has_text(const std::vector<std::string>& texts, std::string_view target) {
    return std::find(texts.begin(), texts.end(), target) != texts.end();
}

void test_hud_device_prompts() {
    NodeRegistry registry = make_registry();
    SceneTree tree;
    Node* root = load_into(tree, registry, R"(
[scene format=1]
[node name="Level" type="Level"]
[node name="Match" type="Match" parent="."]
[node name="Hud" type="Hud" parent="."]
hint_action = "debug_collisions"
hint = "SHAPES"
)");
    if (!root) return;

    Match* match = find_match(&tree);
    CHECK(match != nullptr);
    if (!match) return;
    match->win();

    HudRecordingCanvas kb_canvas;
    tree.input().set_active_device(InputDevice::KeyboardMouse);
    tree.draw(kb_canvas);
    CHECK(has_text(kb_canvas.texts, "F1"));
    CHECK(has_text(kb_canvas.texts, " SHAPES"));
    CHECK(has_text(kb_canvas.texts, "PRESS "));
    CHECK(has_text(kb_canvas.texts, "R"));
    CHECK(has_text(kb_canvas.texts, " TO PLAY AGAIN"));

    HudRecordingCanvas pad_canvas;
    tree.input().set_active_device(InputDevice::Gamepad);
    tree.draw(pad_canvas);
    CHECK(!has_text(pad_canvas.texts, "F1"));
    CHECK(!has_text(pad_canvas.texts, " SHAPES"));
    CHECK(has_text(pad_canvas.texts, "PRESS "));
    CHECK(has_text(pad_canvas.texts, "START"));
    CHECK(has_text(pad_canvas.texts, " TO PLAY AGAIN"));

    HudRecordingCanvas touch_canvas;
    tree.input().set_active_device(InputDevice::Touch);
    tree.draw(touch_canvas);
    CHECK(!has_text(touch_canvas.texts, "F1"));
    CHECK(!has_text(touch_canvas.texts, " SHAPES"));
    CHECK(!has_text(touch_canvas.texts, "PRESS "));
    CHECK(has_text(touch_canvas.texts, "TAP"));
    CHECK(has_text(touch_canvas.texts, " TO PLAY AGAIN"));
}

bool has_sound(const SceneTree& tree, std::string_view path) {
    for (const SoundPlay& s : tree.audio().pending()) {
        if (s.path == path) return true;
    }
    return false;
}

void test_town_sweep_sfx_triggers() {
    NodeRegistry registry = make_registry();
    SceneTree tree;
    Node* root = load_into(tree, registry, R"(
[scene format=1]
[node name="Level" type="Level"]
[node name="Events" type="Events" parent="."]
[node name="Match" type="Match" parent="."]
[node name="Waves" type="Waves" parent="."]
first_delay = 0.0
gap = 10.0
[node name="Wave1" type="Wave" parent="Waves"]
[node name="SpawnLater" type="Spawn" parent="Waves/Wave1"]
scene = "res://scenes/units/buggy.scene"
delay = 10.0
[node name="You" type="Player" parent="."]
team = 0
[node name="Controller" type="HumanController" parent="You"]
[node name="Tank" type="Tank" parent="You"]
position = Vector2(100, 240)
heading_degrees = 0
max_health = 100
reload = 0.2
[node name="CollisionShape2D" type="CollisionShape2D" parent="You/Tank"]
shape = Circle(18)
[node name="Buggy" type="Player" parent="."]
team = 1
[node name="Controller" type="BotController" parent="Buggy"]
[node name="Body" type="Enemy" parent="Buggy"]
position = Vector2(150, 240)
heading_degrees = 180
speed = 0
max_health = 2
reload = 0.2
[node name="CollisionShape2D" type="CollisionShape2D" parent="Buggy/Body"]
shape = Circle(12)
[node name="Heavy" type="Player" parent="."]
team = 1
[node name="Controller" type="BotController" parent="Heavy"]
[node name="Body" type="Enemy" parent="Heavy"]
position = Vector2(260, 240)
heading_degrees = 180
speed = 0
max_health = 4
reload = 10.0
[node name="CollisionShape2D" type="CollisionShape2D" parent="Heavy/Body"]
shape = Circle(12)
[node name="Coin" type="Pickup" parent="."]
position = Vector2(100, 240)
[node name="Boost" type="Powerup" parent="."]
position = Vector2(100, 240)
kind = "rapid_fire"
)");
    if (!root) return;

    bool saw_warning = false;
    bool saw_item = false;
    bool saw_player_shot = false;
    bool saw_enemy_shot = false;
    bool saw_armour_hit = false;
    bool saw_shield_hit = false;
    bool saw_boom = false;
    bool saw_big_boom = false;

    tree.input().press("fire");
    for (int tick = 0; tick < 240; ++tick) {
        tree.step_physics();
        saw_warning = saw_warning || has_sound(tree, "res://assets/sfx/warning.wav");
        saw_item = saw_item || has_sound(tree, "res://assets/sfx/item-get.wav");
        saw_player_shot = saw_player_shot || has_sound(tree, "res://assets/sfx/player-shot.wav");
        saw_enemy_shot = saw_enemy_shot || has_sound(tree, "res://assets/sfx/enemy-shot.wav");
        saw_armour_hit = saw_armour_hit || has_sound(tree, "res://assets/sfx/armour-hit.wav");
        saw_shield_hit = saw_shield_hit || has_sound(tree, "res://assets/sfx/shield-hit.wav");
        saw_boom = saw_boom || has_sound(tree, "res://assets/sfx/boom.wav");
        saw_big_boom = saw_big_boom || has_sound(tree, "res://assets/sfx/big-boom.wav");
        tree.audio().clear_pending();
    }
    tree.input().release("fire");

    CHECK(saw_warning);
    CHECK(saw_item);
    CHECK(saw_player_shot);
    CHECK(saw_enemy_shot);
    CHECK(saw_armour_hit);
    CHECK(saw_shield_hit);
    CHECK(saw_boom);
    CHECK(saw_big_boom);
}

void test_match_music_lifecycle() {
    NodeRegistry registry = make_registry();
    {
        SceneTree tree;
        Node* root = load_into(tree, registry, R"(
[scene format=1]
[node name="Level" type="Level"]
[node name="Match" type="Match" parent="."]
music = "res://assets/music/town-sweep-loop.wav"
music_gain = 0.35
win_music = "res://assets/music/town-sweep-win.wav"
win_music_gain = 0.55
)");
        CHECK(root != nullptr);
        if (!root) return;

        const auto enter_cmds = tree.audio().take_pending_music();
        CHECK(enter_cmds.size() == 1);
        if (enter_cmds.size() == 1) {
            CHECK(enter_cmds[0].kind == MusicCommand::Kind::Play);
            CHECK(enter_cmds[0].path == "res://assets/music/town-sweep-loop.wav");
            CHECK(near(enter_cmds[0].gain, 0.35));
            CHECK(enter_cmds[0].loop);
        }

        Match* match = find_match(&tree);
        CHECK(match != nullptr);
        if (match) match->win();
        const auto win_cmds = tree.audio().take_pending_music();
        CHECK(win_cmds.size() == 1);
        if (win_cmds.size() == 1) {
            CHECK(win_cmds[0].kind == MusicCommand::Kind::Play);
            CHECK(win_cmds[0].path == "res://assets/music/town-sweep-win.wav");
            CHECK(near(win_cmds[0].gain, 0.55));
            CHECK(!win_cmds[0].loop);
        }

        // Removing the Match node stops music cleanly.
        root->queue_free();
        tree.step_physics();
        const auto exit_cmds = tree.audio().take_pending_music();
        CHECK(exit_cmds.size() == 1 && exit_cmds[0].kind == MusicCommand::Kind::Stop);
    }

    SceneTree lose_tree;
    Node* lose_root = load_into(lose_tree, registry, R"(
[scene format=1]
[node name="Level" type="Level"]
[node name="Match" type="Match" parent="."]
music = "res://assets/music/town-sweep-loop.wav"
win_music = "res://assets/music/town-sweep-win.wav"
)");
    CHECK(lose_root != nullptr);
    if (!lose_root) return;
    lose_tree.audio().clear_pending();

    if (Match* m = find_match(&lose_tree)) m->lose();
    const auto lose_cmds = lose_tree.audio().take_pending_music();
    CHECK(lose_cmds.size() == 1);
    if (lose_cmds.size() == 1) {
        CHECK(lose_cmds[0].kind == MusicCommand::Kind::Stop);
    }

    lose_root->queue_free();
    lose_tree.step_physics();
    const auto exit_cmds = lose_tree.audio().take_pending_music();
    CHECK(exit_cmds.size() == 1);
    if (exit_cmds.size() == 1) {
        CHECK(exit_cmds[0].kind == MusicCommand::Kind::Stop);
    }
}

// A tape of ordinary player commands, not SDL events. Recording asks the
// real collectors (P1's device, the wingman); playback asks neither.
class InputTape : public TownSession {
public:
    InputTape(AgreedStep schedule, bool predict, std::vector<TownInputs>& tape, bool record,
              bool wrong_guesses = false)
        : TownSession(true, schedule, predict), tape_(tape), record_(record), wrong_guesses_(wrong_guesses) {}

    // Scripted P1 controls while recording, by local tick.
    void (*script)(uint64_t tick, Input& input) = nullptr;

protected:
    PlayerInput collect_local() override {
        if (record_) {
            if (script) script(next_, get_tree()->input());
            current_[0] = TownSession::collect_local();
            return current_[0];
        }
        return next_ < tape_.size() ? tape_[next_][0] : PlayerInput{};
    }

    PlayerInput collect_remote() override {
        PlayerInput remote;
        if (record_) {
            remote = TownSession::collect_remote();
            current_[1] = remote;
            tape_.push_back(current_);
        } else if (next_ < tape_.size()) {
            remote = tape_[next_][1];
        }
        ++next_;
        return remote;
    }

    // Deliberately wrong guesses for both players: whatever they change,
    // the rollback has to undo.
    TownInputs guess_inputs(const TownInputs& queued) const override {
        if (!wrong_guesses_) return TownSession::guess_inputs(queued);
        const real_t sway = (++guesses_ / 7) % 2 == 0 ? 1.0f : -1.0f;
        return {PlayerInput{sway, 1, true}, PlayerInput{-sway, 1, true}};
    }

private:
    std::vector<TownInputs>& tape_;
    TownInputs current_{};
    size_t next_ = 0;
    bool record_;
    bool wrong_guesses_;
    mutable unsigned guesses_ = 0;
};

class SampleBytes : public Trace {
public:
    std::string bytes;
    bool open(const std::string&) override { return true; }
    bool finish() override { return !has_error(); }
private:
    bool accept_bytes(const char* p, size_t n) override { bytes.append(p, n); return true; }
};

int count_named(const Node* node, std::string_view name) {
    if (!node) return 0;
    int count = node->get_name() == name ? 1 : 0;
    for (int i = 0; i < node->get_child_count(); ++i) count += count_named(node->get_child(i), name);
    return count;
}

// One co-op run of the Town Sweep tour on a tape.
struct CoopRun {
    NodeRegistry registry = make_registry();
    SampleBytes trace;
    SceneTree tree;
    InputTape* session = nullptr;
    Node* crew = nullptr;

    CoopRun(const char* resources, AgreedStep mode, bool predict, std::vector<TownInputs>& tape, bool record,
            bool wrong_guesses = false, const ReplicationOptions* options = nullptr, int sim_hz = 60)
        : tree(sim_hz) {
        tree.registry = &registry;
        tree.res_root = resources;
        tree.sim_trace = &trace;
        session = tree.get_root()->add_child<InputTape>(mode, predict, tape, record, wrong_guesses);
        SceneError error;
        if (options) session->enable_replication(*options);
        CHECK(tree.change_scene_now("res://scenes/townsweep.scene", &error));
        const auto crews = tree.get_nodes_in_group("town_crew");
        CHECK(crews.size() == 1 && tree.get_nodes_in_group("players").size() == 2);
        if (crews.size() == 1) crew = crews.front();
        // Playback never asks the wingman.
        if (crew && !record && !options) crew->remove_child(crew->get_node("WingmanInput"));
    }

    ControlledVehicle* tank(const char* player) const {
        return crew ? as_controlled_vehicle(crew->get_node(std::string(player) + "/Tank")) : nullptr;
    }
    void advance() { tree.advance(tree.get_physics_delta()); }
    void check_rollback() const {
        CHECK(tree.get_prediction_violations() == 0);
        CHECK(session->get_restore_failures() == 0);
        CHECK(!trace.has_error());
    }
};

// Puts an enemy tank straight ahead of P1's tank in a Town Sweep world.
ControlledVehicle* add_enemy_tank_ahead(SceneTree& world, real_t distance) {
    const char* path = "res://scenes/units/enemy_tank.scene";
    const auto arenas = world.get_nodes_in_group("vehicle_world");
    auto* shooter = arenas.empty() ? nullptr : as_controlled_vehicle(arenas.front()->get_node("Crew/You/Tank"));
    SceneError error;
    auto unit = world.instantiate(path, &error);
    CHECK(shooter && unit);
    if (!shooter || !unit) return nullptr;
    const real_t heading = shooter->shown(shooter->heading);
    const Vec2 at = shooter->position + Vec2{std::cos(heading), std::sin(heading)} * distance;
    CHECK(unit->set("position", Value::of(at)));
    auto* body = as_controlled_vehicle(arenas.front()->add_child(std::move(unit))->get_node("Body"));
    CHECK(body != nullptr);
    if (body) body->unit_scene = path;
    return body;
}

// Runs a co-op tour where P1 fires one shell at an enemy tank `distance`
// ahead, and counts the frames P1 heard it hit.
struct OneHit {
    int heard = 0;
    int health = 0;
};

OneHit fire_one_hit(const char* resources, unsigned delay, real_t distance, bool replicate) {
    std::vector<TownInputs> tape(80);
    tape[1][0].fire = true;
    ReplicationOptions options;
    options.delay = delay;
    CoopRun co(resources, AgreedStep::Fixed, true, tape, false, false, replicate ? &options : nullptr);
    OneHit result;
    if (replicate) co.advance();  // creates the server
    SceneTree& authority = replicate ? co.session->replication()->server() : co.tree;
    ControlledVehicle* target = add_enemy_tank_ahead(authority, distance);
    if (!target) return result;
    for (int frame = 0; frame < 70; ++frame) {
        co.tree.audio().clear_pending();
        co.advance();
        if (has_sound(co.tree, "res://assets/sfx/armour-hit.wav")) ++result.heard;
    }
    result.health = target->get_health();
    co.check_rollback();
    return result;
}

// A shell that hits inside the delay window never reaches a present tick,
// so its flash and sound come when the hit is agreed. One that was already
// shown isn't shown again, and a replicated client, which has no real
// shells, shows a hit when the lower health arrives.
void test_each_hit_is_shown_once(const char* resources) {
    for (const bool replicate : {false, true}) {
        for (const unsigned delay : {4u, 16u}) {
            if (!replicate && delay != 4) continue;  // --predict has one delay
            for (const real_t distance : {60.0f, 90.0f, 200.0f}) {
                const OneHit hit = fire_one_hit(resources, delay, distance, replicate);
                if (hit.heard != 1 || hit.health != 3) {
                    std::printf("%s delay %u distance %.0f: heard %d, health %d\n",
                                replicate ? "replicate" : "predict", delay, static_cast<double>(distance),
                                hit.heard, hit.health);
                }
                CHECK(hit.health == 3);
                CHECK(hit.heard == 1);
            }
        }
    }
}

void test_coop_commands(const char* resources) {
    constexpr int ticks = 360;  // full cycles of the six-step jitter pattern
    struct Mode {
        AgreedStep step;
        bool predict;
    };
    const Mode modes[] = {{AgreedStep::Normal, false}, {AgreedStep::Normal, false}, {AgreedStep::Fixed, false},
                          {AgreedStep::Jitter, false}, {AgreedStep::Fixed, true},   {AgreedStep::Jitter, true}};
    std::vector<TownInputs> tape;
    std::string baseline;
    for (int run = 0; run < 6; ++run) {
        const bool record = run == 0;
        const Mode mode = modes[run];
        CoopRun co(resources, mode.step, mode.predict, tape, record);
        if (!co.crew || !co.tank("You") || !co.tank("Wingman")) return;
        CHECK(co.tank("You")->get_team() == co.tank("Wingman")->get_team());
        Node* arena = co.crew->get_parent();
        // Let four more local inputs arrive in fixed-delay mode so all
        // runs end at the same agreed tick, rather than the same frame.
        const int frames = ticks + (mode.step == AgreedStep::Fixed ? 4 : 0);
        for (int frame = 0; frame < frames; ++frame) {
            if (record) {
                co.tree.input().set_action_strength("fire", frame == 1 ? 1 : 0);
                co.tree.input().set_action_strength("move_up", frame >= 12 && frame < 65 ? 1 : 0);
                co.tree.input().set_action_strength("move_left", frame >= 28 && frame < 57 ? 0.5f : 0);
            }
            const uint64_t before = co.session->get_agreed_tick();
            co.advance();
            const uint64_t agreed = co.session->get_agreed_tick() - before;
            if (mode.step == AgreedStep::Jitter && frame < 3) CHECK(agreed == (frame == 2 ? 3u : 0u));
            if (mode.step == AgreedStep::Fixed && frame < 4) CHECK(agreed == 0);
            // Command index 1 fires a real shell on the second agreed tick,
            // regardless of frame.
            if (frame < 8) CHECK(count_bullets(arena) == (co.session->get_agreed_tick() >= 2 ? 1 : 0));
            // With prediction, the shot is shown at once, on the local clock.
            if (mode.predict && frame >= 1 && frame < 8) {
                CHECK(count_named(co.tree.cosmetic_root, "CosmeticShot") == 1);
            }
        }
        CHECK(co.session->get_agreed_tick() == ticks);
        CHECK(!co.trace.bytes.empty());
        if (mode.predict) co.check_rollback();
        if (record) {
            CHECK(tape.size() == ticks);
            CHECK(std::any_of(tape.begin(), tape.end(), [](const TownInputs& in) {
                return in[1].turn != 0 || in[1].drive != 0;
            }));
            baseline = co.trace.bytes;
        } else {
            CHECK(co.trace.bytes == baseline);
        }
    }
}

// P1 drives up the middle road through two powerups, firing in bursts,
// then turns off along the cross streets. The wingman plays for real.
void long_run_script(uint64_t t, Input& input) {
    input.set_action_strength("move_up", (t >= 10 && t < 130) || (t >= 340 && t < 420) || (t >= 700 && t < 820) ? 1 : 0);
    input.set_action_strength("move_right", t >= 300 && t < 340 ? 1 : 0);
    input.set_action_strength("move_left", t >= 640 && t < 700 ? 1 : 0);
    input.set_action_strength("fire", t >= 100 && (t / 20) % 2 == 0 ? 1 : 0);
}

// Rollback must undo whatever a predicted tick did, however wrong the guess.
// Predict with deliberately wrong inputs for both players and compare the
// agreed ticks with a run that never predicted.
void test_rollback_undoes_wrong_guesses(const char* resources) {
    constexpr int ticks = 1500;
    std::vector<TownInputs> tape;
    std::string baseline;
    int destroyed = 0;
    bool boosted = false;
    {
        CoopRun co(resources, AgreedStep::Normal, false, tape, true);
        if (!co.crew) return;
        co.session->script = long_run_script;
        Events* events = find_events(&co.tree);
        CHECK(events != nullptr);
        if (!events) return;
        const int connection = events->unit_destroyed.connect([&](const UnitDestroyed&) { ++destroyed; });
        for (int frame = 0; frame < ticks; ++frame) {
            co.advance();
            for (const char* player : {"You", "Wingman"}) {
                const ControlledVehicle* v = co.tank(player);
                boosted = boosted || (v && (v->has_fire_rate_boost() || v->has_temporary_weapon()));
            }
        }
        events->unit_destroyed.disconnect(connection);
        baseline = co.trace.bytes;
    }
    // The run must reach the hard cases: shells in flight, collected
    // powerups, waves and deaths.
    CHECK(destroyed >= 2);
    CHECK(boosted);

    for (const AgreedStep step : {AgreedStep::Fixed, AgreedStep::Jitter}) {
        CoopRun co(resources, step, true, tape, false, true);
        if (!co.crew) return;
        bool shells_in_flight = false;
        size_t largest = 0;
        for (int frame = 0; frame < ticks + 4; ++frame) {
            co.advance();
            shells_in_flight = shells_in_flight || count_bullets(co.crew->get_parent()) > 0;
            largest = std::max(largest, co.session->get_checkpoint_bytes());
        }
        CHECK(shells_in_flight && largest > 0);
        CHECK(co.session->get_agreed_tick() >= ticks);
        co.check_rollback();
        // Compare the agreed ticks both runs completed.
        CHECK(co.trace.bytes.size() >= baseline.size());
        CHECK(co.trace.bytes.compare(0, baseline.size(), baseline) == 0);
        std::printf("rollback with wrong guesses (%s): largest checkpoint %zu bytes\n",
                    step == AgreedStep::Fixed ? "fixed" : "jitter", largest);
    }
}

void test_visual_smoother() {
    const auto at = [](real_t x, real_t heading = 0) { return VisualPose{{x, 0}, heading, 0}; };
    VisualSmoother s;
    // Off until a session gives it a rate.
    s.finish(1, at(0));
    s.reach(1, at(30));
    CHECK(s.get_offset().position == Vec2{});

    // Ordinary motion is not an error.
    s = {};
    s.decay_rate = 10;
    s.reach(9, at(8));
    s.reach(10, at(10));
    s.finish(10, at(10));
    s.reach(8, at(6));
    s.reach(9, at(8));
    s.reach(10, at(10));
    s.reach(11, at(12));
    s.finish(11, at(12));
    CHECK(s.get_offset().position == Vec2{} && s.get_last_correction() == 0);

    // A correction is measured at the tick that was shown, and drawing
    // stays there before gliding. Headings go the short way round.
    s.reach(11, at(5, 3.1f));
    s.reach(12, at(7, 3.1f));
    s.finish(12, at(7, 3.1f));
    CHECK(near(s.get_offset().position.x, 7) && near(s.get_last_correction(), 7));
    s = {};
    s.decay_rate = 10;
    s.finish(1, at(0, 3.1f));
    s.reach(1, at(0, -3.1f));
    CHECK(near(s.get_offset().heading, 6.2 - 2 * 3.14159265, 1e-3));

    // It fades by the clock, not the frame rate, and ends at zero.
    VisualSmoother slow = s, fast = s;
    slow.finish(1, at(0));
    fast.finish(1, at(0));
    slow.reach(1, at(-20));
    fast.reach(1, at(-20));
    slow.decay(1.0 / 30);
    fast.decay(1.0 / 60);
    fast.decay(1.0 / 60);
    CHECK(near(slow.get_offset().position.x, fast.get_offset().position.x));
    CHECK(slow.get_offset().position.x < 20 && slow.get_offset().position.x > 10);
    for (int i = 0; i < 120; ++i) fast.decay(1.0 / 60);
    CHECK(fast.get_offset().position == Vec2{} && fast.get_offset().heading == 0);

    // Received every tick, nothing is predicted: driving isn't an error,
    // even though no timeline has a step to show the speed.
    s = {};
    s.decay_rate = 10;
    for (uint64_t tick = 1; tick < 10; ++tick) {
        s.reach(tick, at(static_cast<real_t>(tick) * 7));
        s.finish(tick, at(static_cast<real_t>(tick) * 7));
        CHECK(s.get_offset().position == Vec2{});
    }

    // Too far to glide, or moved on purpose: shown there at once.
    s = {};
    s.decay_rate = 10;
    s.finish(1, at(0));
    s.reach(1, at(s.snap_distance + 1));
    CHECK(s.get_offset().position == Vec2{});
    s = {};
    s.decay_rate = 10;
    s.finish(1, at(0));
    s.snap();
    s.reach(1, at(20));
    s.finish(2, at(20));
    CHECK(s.get_offset().position == Vec2{});

    // A two-tick step that jumps the shown tick is measured half way, and a
    // timeline that starts one tick late allows for a tick of motion.
    s = {};
    s.decay_rate = 10;
    s.reach(9, at(8));
    s.finish(10, at(10));
    s.reach(9, at(8));
    s.reach(11, at(12));
    CHECK(near(s.get_last_correction(), 0));
    s = {};
    s.decay_rate = 10;
    s.reach(9, at(8));
    s.reach(10, at(10));
    s.finish(10, at(10));
    s.reach(11, at(12));
    CHECK(near(s.get_last_correction(), 0));
}

// How a kind of vehicle moved on screen: the size of each frame's step and
// how much it changed from the last, simulated (what is drawn without
// smoothing) and as drawn.
struct MotionMeter {
    struct Track {
        Vec2 position{};
        Vec2 step{};
        int frames = 0;
        real_t worst_step = 0;
        double change_squared = 0;
        int changes = 0;
        int pops = 0;  // a step over three times full speed

        void add(Vec2 at) {
            const Vec2 moved = at - position;
            if (moved.length() > 100) frames = 0;  // a respawn: a new track
            if (frames > 0) {
                worst_step = std::max(worst_step, moved.length());
                if (moved.length() > 3 * 140.0f / 60) ++pops;
            }
            if (frames > 1) {
                change_squared += static_cast<double>((moved - step).dot(moved - step));
                ++changes;
            }
            position = at;
            step = moved;
            ++frames;
        }
        double roughness() const { return changes > 0 ? std::sqrt(change_squared / changes) : 0; }
    };
    Track simulated, drawn;
    real_t worst_correction = 0;
    real_t worst_offset = 0;
    int corrections = 0;
    // By completed tick: where it was shown, and later where it really was.
    std::map<uint64_t, std::pair<Vec2, Vec2>> shown;  // simulated, drawn
    std::map<uint64_t, Vec2> truth;

    // Root mean square distance from the truth at the tick shown.
    double off_truth(bool as_drawn) const {
        double sum = 0;
        int count = 0;
        for (const auto& [tick, at] : truth) {
            const auto it = shown.find(tick);
            if (it == shown.end() || (it->second.first - at).length() > 100) continue;  // a respawn not yet agreed
            const Vec2 miss = (as_drawn ? it->second.second : it->second.first) - at;
            sum += static_cast<double>(miss.dot(miss));
            ++count;
        }
        return count > 0 ? std::sqrt(sum / count) : 0;
    }

    void add(uint64_t tick, const ControlledVehicle& body) {
        shown[tick] = {body.position, body.get_drawn_pose().position};
        simulated.add(body.position);
        drawn.add(body.get_drawn_pose().position);
        const real_t correction = body.smoother.get_last_correction();
        worst_correction = std::max(worst_correction, correction);
        if (correction > 0.05f) ++corrections;
        worst_offset = std::max(worst_offset, body.smoother.get_offset().position.length());
    }
    void print(const char* run, const char* who) const {
        std::printf("%s %s: corrections %d worst %.1f px | worst frame step %.1f -> %.1f px | pops %d -> %d | "
                    "roughness %.2f -> %.2f px | off truth %.1f -> %.1f px | worst offset %.1f px\n",
                    run, who, corrections, static_cast<double>(worst_correction),
                    static_cast<double>(simulated.worst_step), static_cast<double>(drawn.worst_step),
                    simulated.pops, drawn.pops, simulated.roughness(), drawn.roughness(),
                    off_truth(false), off_truth(true),
                    static_cast<double>(worst_offset));
    }
};

struct SmoothingMode {
    const char* name;
    AgreedStep step;
    bool replicate;
    PredictionPolicy policy = PredictionPolicy::Full;
    unsigned budget = 512;
    unsigned delay = 4;
    unsigned send_hz = 20;
    real_t remote_rate = 10;
};

struct SmoothingRun {
    std::string trace;
    std::vector<Vec2> view;  // both tanks as simulated, frame by frame
    MotionMeter tanks[2];
};

// --predict replays a tape. The replicated runs play live, because a tape
// never asks the wingman, and without its orders the client would predict
// P2 standing still.
SmoothingRun run_smoothing(const char* resources, const SmoothingMode& mode, std::vector<TownInputs> tape,
                           bool smooth) {
    constexpr int ticks = 1500;
    ReplicationOptions options;
    options.policy = mode.policy;
    options.budget = mode.budget;
    options.delay = mode.delay;
    options.send_hz = mode.send_hz;
    if (mode.replicate) tape.clear();
    CoopRun co(resources, mode.step, true, tape, mode.replicate, false, mode.replicate ? &options : nullptr);
    SmoothingRun run;
    if (!co.crew) return run;
    if (mode.replicate) co.session->script = long_run_script;
    co.session->set_smoothing({smooth, 20, mode.remote_rate});
    for (int i = 0; i < ticks; ++i) {
        co.advance();
        for (Node* node : co.tree.get_nodes_in_group("players")) {
            const auto* body = as_controlled_vehicle(node);
            run.tanks[body->is_in_group("wingman") ? 1 : 0].add(static_cast<uint64_t>(i) + 1, *body);
            run.view.push_back(body->position);
        }
        if (!mode.replicate) continue;
        for (Node* node : co.session->replication()->server().get_nodes_in_group("players")) {
            run.tanks[node->is_in_group("wingman") ? 1 : 0].truth[co.session->get_agreed_tick()] =
                as_controlled_vehicle(node)->position;
        }
    }
    co.check_rollback();
    run.trace = co.trace.bytes;
    return run;
}

// Smoothing changes what is drawn and nothing else: the agreed trace and
// the predicted view are the same with and without it under every schedule
// and policy, and P2's corrections become smaller steps.
void test_smoothing(const char* resources) {
    std::vector<TownInputs> tape;
    std::map<uint64_t, Vec2> truth[2];
    std::string baseline;
    {
        CoopRun base(resources, AgreedStep::Normal, false, tape, true);
        base.session->script = long_run_script;
        for (uint64_t tick = 1; tick <= 1500; ++tick) {
            base.advance();
            for (int slot = 0; slot < 2; ++slot) {
                if (const auto* tank = base.tank(slot == 0 ? "You" : "Wingman")) truth[slot][tick] = tank->position;
            }
        }
        baseline = base.trace.bytes;
    }
    CHECK(!baseline.empty());

    constexpr auto kFull = PredictionPolicy::Full;
    // At 20 Hz every snapshot falls on a tick where the jitter pattern has
    // caught up, so the jittered run sends at 60 Hz to meet the stalls.
    const SmoothingMode modes[] = {
        {"predict normal", AgreedStep::Normal, false},
        {"predict fixed", AgreedStep::Fixed, false},
        {"predict jitter", AgreedStep::Jitter, false},
        {"replicate no delay", AgreedStep::Normal, true},
        {"replicate jitter 60 Hz", AgreedStep::Jitter, true, kFull, 512, 4, 60},
        {"replicate full 160B delay 16", AgreedStep::Fixed, true, kFull, 160, 16},
        {"replicate reduced 160B delay 16", AgreedStep::Fixed, true, PredictionPolicy::Reduced, 160, 16},
        {"replicate p1 160B delay 16", AgreedStep::Fixed, true, PredictionPolicy::Local, 160, 16},
    };
    for (const SmoothingMode& mode : modes) {
        const SmoothingRun plain = run_smoothing(resources, mode, tape, false);
        SmoothingRun smooth = run_smoothing(resources, mode, tape, true);
        CHECK(!smooth.trace.empty() && smooth.trace == plain.trace);
        CHECK(smooth.view == plain.view);
        if (!mode.replicate) {
            CHECK(baseline.compare(0, smooth.trace.size(), smooth.trace) == 0);
            for (int slot = 0; slot < 2; ++slot) smooth.tanks[slot].truth = truth[slot];
        }
        CHECK(plain.tanks[0].worst_offset == 0 && plain.tanks[1].worst_offset == 0);
        smooth.tanks[0].print(mode.name, "P1");
        smooth.tanks[1].print(mode.name, "P2");
        const MotionMeter& p2 = smooth.tanks[1];
        // Not predicted, or nothing to predict: drawn where it is.
        const bool predicted = mode.policy != PredictionPolicy::Local &&
                               (mode.replicate || mode.step != AgreedStep::Normal);
        if (!predicted) CHECK(p2.worst_offset == 0);
        else CHECK(p2.corrections > 0 && p2.drawn.roughness() < p2.simulated.roughness());
    }
}

// Prints what each fade rate buys and costs. Not a test: run it by hand with
// combat_tests --smoothing-rates DIR.
void print_smoothing_rates(const char* resources) {
    for (const real_t rate : {5.0f, 10.0f, 20.0f, 40.0f}) {
        std::printf("remote rate %.0f\n", static_cast<double>(rate));
        for (const SmoothingMode& mode :
             {SmoothingMode{"  delay 4", AgreedStep::Fixed, true, PredictionPolicy::Full, 512, 4, 20, rate},
              SmoothingMode{"  160B delay 16", AgreedStep::Fixed, true, PredictionPolicy::Full, 160, 16, 20, rate}}) {
            run_smoothing(resources, mode, {}, true).tanks[1].print(mode.name, "P2");
        }
    }
}

void test_snapshot_buffer() {
    const auto at = [](real_t x, real_t heading = 0) { return VisualPose{{x, 0}, heading, heading}; };
    SnapshotBuffer poses;
    CHECK(poses.empty() && poses.sample(5).position == Vec2{});
    poses.add(3, at(10, 3.1f), false);
    poses.add(6, at(16, -3.1f), false);
    poses.add(6, at(99), false);  // late or repeated: ignored
    poses.add(4, at(99), false);
    // Between ticks, and the short way round.
    CHECK(near(poses.sample(4.5).position.x, 13));
    CHECK(near(std::fabs(poses.sample(4.5).heading), 3.14159265, 1e-3));
    CHECK(near(poses.sample(6).position.x, 16));
    // Holds at both ends rather than guessing.
    CHECK(near(poses.sample(1).position.x, 10) && near(poses.sample(50).position.x, 16));
    // A respawn happens at its own tick, not over the ticks before it.
    poses.add(9, at(300), true);
    poses.add(12, at(306), false);
    CHECK(near(poses.sample(8.9).position.x, 16) && near(poses.sample(9).position.x, 300));
    CHECK(near(poses.sample(10.5).position.x, 303));
    for (uint64_t tick = 13; tick < 200; ++tick) poses.add(tick, at(static_cast<real_t>(tick)), false);
    CHECK(near(poses.sample(0).position.x, 136) && near(poses.sample(199).position.x, 199));

    // Changing source keeps the vehicle where it was drawn, then glides.
    VisualSmoother s;
    s.carry(at(20), at(0));
    CHECK(s.get_offset().position == Vec2{});  // off
    s.decay_rate = 10;
    s.finish(1, at(20));
    s.stop_tracking();
    s.carry(at(20), at(0));
    CHECK(near(s.get_offset().position.x, 20));
    // Predicted again: the pose from tick 1 is not a prediction to correct.
    s.reach(5, at(40));
    s.finish(6, at(42));
    CHECK(near(s.get_offset().position.x, 20) && s.get_last_correction() == 0);
}

struct RemoteMode {
    const char* name;
    AgreedStep step;
    PredictionPolicy policy;
    unsigned budget;
    unsigned delay;
    unsigned send_hz = 20;
    unsigned interp_delay = 0;
    bool smooth = true;
    double frame_hz = 60;
};

// How vehicles the client doesn't predict moved on screen.
struct RemoteRun {
    std::string trace;
    std::vector<Vec2> view;  // every vehicle as simulated, frame by frame
    std::map<int, MotionMeter> vehicles;  // frames drawn from received poses
    uint64_t views = 0, held = 0;
    // Distance of drawn P2 from the server's P2 at the tick being shown.
    double worst_view_error = 0, view_error_squared = 0;
    int compared = 0;
    // An enemy starting or ceasing to be predicted.
    int entered = 0, left = 0;
    real_t worst_gap = 0;   // drawn away from where it collides
    int offset_frames = 0;  // drawn from received poses, but not exactly there
    real_t worst_crossing_simulated = 0, worst_crossing_drawn = 0;
    real_t worst_backward = 0;  // drawn moving against its own path, a frame
    int backward_frames = 0;

    void print(const char* name) const {
        real_t simulated = 0, drawn = 0;
        double rough_simulated = 0, rough_drawn = 0;
        int pops_simulated = 0, pops_drawn = 0, changes = 0;
        for (const auto& [owner, m] : vehicles) {
            simulated = std::max(simulated, m.simulated.worst_step);
            drawn = std::max(drawn, m.drawn.worst_step);
            pops_simulated += m.simulated.pops;
            pops_drawn += m.drawn.pops;
            rough_simulated += m.simulated.change_squared;
            rough_drawn += m.drawn.change_squared;
            changes += m.drawn.changes;
        }
        changes = std::max(1, changes);
        std::printf("%s: worst step %.1f -> %.1f px | pops %d -> %d | roughness %.2f -> %.2f px | held %llu of %llu | "
                    "drawn up to %.1f px from where it collides",
                    name, static_cast<double>(simulated), static_cast<double>(drawn), pops_simulated, pops_drawn,
                    std::sqrt(rough_simulated / changes), std::sqrt(rough_drawn / changes),
                    static_cast<unsigned long long>(held), static_cast<unsigned long long>(views),
                    static_cast<double>(worst_gap));
        if (compared > 0) {
            std::printf(" | P2 off its past %.2f px, worst %.1f", std::sqrt(view_error_squared / compared),
                        worst_view_error);
        }
        std::printf("\n");
        if (entered + left > 0) {
            std::printf("    crossings: %d in, %d out | worst step there %.1f simulated, %.1f drawn px | "
                        "moved backward %d frames, worst %.1f px | offset on %d frames\n",
                        entered, left, static_cast<double>(worst_crossing_simulated),
                        static_cast<double>(worst_crossing_drawn), backward_frames,
                        static_cast<double>(worst_backward), offset_frames);
        }
    }
};

RemoteRun run_remotes(const char* resources, const RemoteMode& mode, bool interpolate) {
    ReplicationOptions options;
    options.policy = mode.policy;
    options.budget = mode.budget;
    options.delay = mode.delay;
    options.send_hz = mode.send_hz;
    options.interpolate = interpolate;
    options.interp_delay = mode.interp_delay;
    std::vector<TownInputs> tape;
    CoopRun co(resources, mode.step, true, tape, true, false, &options);
    RemoteRun run;
    if (!co.crew) return run;
    co.session->script = long_run_script;
    co.session->set_smoothing({mode.smooth, 20, 10});
    struct Last {
        bool sampled = false;
        Vec2 simulated{}, drawn{};
        int since_crossing = 1000;
    };
    std::map<int, Last> last;
    std::map<uint64_t, Vec2> truth;
    co.advance();  // creates the server
    const TownReplication& replication = *co.session->replication();
    const int frames = static_cast<int>(1500 * mode.frame_hz / 60);
    for (int i = 0; i < frames; ++i) {
        co.tree.advance(1.0 / mode.frame_hz);
        for (Node* node : co.session->replication()->server().get_nodes_in_group("wingman")) {
            truth[co.session->get_agreed_tick()] = as_controlled_vehicle(node)->position;
        }
        for (Node* node : co.tree.get_nodes_in_group("vehicles")) {
            const auto* body = as_controlled_vehicle(node);
            run.view.push_back(body->position);
            if (node->is_in_group("players") && !node->is_in_group("wingman")) continue;
            const Vec2 drawn = body->get_drawn_pose().position;
            const bool sampled = body->view_pose.has_value();
            const int owner = body->get_owner_id();
            const auto found = last.find(owner);
            if (sampled) {
                MotionMeter& meter = run.vehicles[owner];
                // It was predicted in between: a new track.
                if (found != last.end() && !found->second.sampled) meter.simulated.frames = meter.drawn.frames = 0;
                meter.add(static_cast<uint64_t>(i), *body);
                // A respawn is shown at its own tick, so it is far off until then.
                const real_t gap = (drawn - body->position).length();
                if (gap < 100) run.worst_gap = std::max(run.worst_gap, gap);
            }
            if (sampled && body->smoother.get_offset().position != Vec2{}) ++run.offset_frames;
            if (found != last.end()) {
                Last& was = found->second;
                const Vec2 step = drawn - was.drawn;
                ++was.since_crossing;
                if (was.sampled != sampled) {
                    ++(sampled ? run.left : run.entered);
                    was.since_crossing = 0;
                    run.worst_crossing_simulated =
                        std::max(run.worst_crossing_simulated, (body->position - was.simulated).length());
                    run.worst_crossing_drawn = std::max(run.worst_crossing_drawn, step.length());
                }
                if (was.since_crossing < 60) {
                    const real_t heading = body->get_drawn_pose().heading;
                    const real_t along = step.dot({std::cos(heading), std::sin(heading)});
                    if (along < -0.5f) ++run.backward_frames;
                    run.worst_backward = std::max(run.worst_backward, -along);
                }
                was = {sampled, body->position, drawn, was.since_crossing};
            } else {
                last[owner] = {sampled, body->position, drawn};
            }
            if (sampled && node->is_in_group("wingman")) {
                const double at = replication.get_view_tick();
                const auto from = truth.find(static_cast<uint64_t>(at));
                // On a whole tick the next one, which jitter can skip, isn't needed.
                const auto to = at > std::floor(at) ? truth.find(static_cast<uint64_t>(at) + 1) : from;
                if (from != truth.end() && to != truth.end() && (to->second - from->second).length() < 50) {
                    const Vec2 real = from->second + (to->second - from->second) * static_cast<real_t>(at - std::floor(at));
                    const double miss = static_cast<double>((drawn - real).length());
                    if (miss < 100) {
                        run.worst_view_error = std::max(run.worst_view_error, miss);
                        run.view_error_squared += miss * miss;
                        ++run.compared;
                    }
                }
            }
        }
    }
    run.views = replication.stats().views;
    run.held = replication.stats().held_views;
    co.check_rollback();
    run.trace = co.trace.bytes;
    return run;
}

// Snapshot interpolation changes what is drawn and nothing else.
void test_interpolation(const char* resources) {
    constexpr auto kLocal = PredictionPolicy::Local;
    constexpr auto kDistance = PredictionPolicy::Distance;
    const RemoteMode modes[] = {
        {"p1 no delay", AgreedStep::Normal, kLocal, 512, 0},
        {"p1 delay 4", AgreedStep::Fixed, kLocal, 512, 4},
        {"p1 jitter 60 Hz", AgreedStep::Jitter, kLocal, 512, 0, 60},
        {"p1 160B delay 16", AgreedStep::Fixed, kLocal, 160, 16},
        {"distance delay 4", AgreedStep::Fixed, kDistance, 512, 4},
        {"distance 160B delay 16", AgreedStep::Fixed, kDistance, 160, 16},
        {"distance delay 4, no --smooth", AgreedStep::Fixed, kDistance, 512, 4, 20, 0, false},
        {"distance 160B delay 16, no --smooth", AgreedStep::Fixed, kDistance, 160, 16, 20, 0, false},
        {"p1 delay 4, 144 fps", AgreedStep::Fixed, kLocal, 512, 4, 20, 0, true, 144},
    };
    for (const RemoteMode& mode : modes) {
        const RemoteRun plain = run_remotes(resources, mode, false);
        const RemoteRun smooth = run_remotes(resources, mode, true);
        CHECK(!smooth.trace.empty() && smooth.trace == plain.trace);
        CHECK(smooth.view == plain.view);
        CHECK(plain.views == 0 && smooth.views > 0);
        smooth.print(mode.name);
        // Nothing is predicted, so there is no error to smooth. Only a
        // vehicle that has just stopped being predicted has an offset.
        if (mode.policy == PredictionPolicy::Local) CHECK(smooth.offset_frames == 0);
        for (const auto& [owner, vehicle] : smooth.vehicles) {
            CHECK(vehicle.drawn.worst_step <= vehicle.simulated.worst_step + 0.1f);
        }
        if (mode.policy == PredictionPolicy::Distance) {
            CHECK(smooth.entered > 0 && smooth.left > 0);
            if (mode.smooth) CHECK(smooth.worst_crossing_drawn < smooth.worst_crossing_simulated);
        } else if (mode.budget == 512) {
            // Every pose arrives in time, so P2 is drawn on its real path.
            CHECK(smooth.vehicles.size() > 1 && smooth.compared > 500);
            CHECK(smooth.worst_view_error < 3);
        }
    }
}

// Prints what each interpolation delay buys. Not a test: run it by hand with
// combat_tests --interp-delays DIR.
void print_interp_delays(const char* resources) {
    for (const unsigned budget : {512u, 160u}) {
        for (const unsigned ticks : {1u, 3u, 6u, 9u, 12u, 24u}) {
            char name[64];
            std::snprintf(name, sizeof name, "%uB, %u ticks behind", budget, ticks);
            run_remotes(resources, {name, AgreedStep::Fixed, PredictionPolicy::Local, budget, 4, 20, ticks}, true)
                .print(name);
        }
    }
}

void test_tick_poses() {
    const auto at = [](real_t x, real_t heading = 0) { return VisualPose{{x, 0}, heading, heading}; };
    TickPoses poses;
    poses.reach(4, at(10, 3.1f), false);
    CHECK(near(poses.sample(3.5).position.x, 10));  // nothing known before it
    poses.reach(5, at(14, -3.1f), false);
    poses.finish();
    CHECK(near(poses.sample(4).position.x, 10) && near(poses.sample(4.25).position.x, 11));
    CHECK(near(std::fabs(poses.sample(4.5).heading), 3.14159265, 1e-3));
    CHECK(near(poses.sample(3).position.x, 10) && near(poses.sample(9).position.x, 14));

    // The corrected timeline is blended within itself, not with the old one.
    poses.reach(3, at(26), false);
    poses.reach(4, at(30), false);
    poses.reach(5, at(34), false);
    poses.reach(6, at(38), false);
    poses.finish();
    CHECK(near(poses.sample(5).position.x, 34) && near(poses.sample(5.5).position.x, 36));
    // One that starts at the present has no earlier pose: work back at the
    // last speed.
    poses.reach(7, at(52), false);
    poses.finish();
    CHECK(near(poses.sample(6).position.x, 48) && near(poses.sample(7).position.x, 52));
    // A two-tick step is spread over both ticks.
    poses.reach(7, at(52), false);
    poses.reach(9, at(60), false);
    poses.finish();
    CHECK(near(poses.sample(7.5).position.x, 54));
    // Received at every tick: the path between them is real.
    TickPoses received;
    for (uint64_t tick = 1; tick < 5; ++tick) {
        received.reach(tick, at(static_cast<real_t>(tick) * 6), false);
        received.finish();
    }
    CHECK(near(received.sample(3).position.x, 18) && near(received.sample(3.5).position.x, 21));
    // A respawn isn't travel.
    poses.reach(9, at(60), false);
    poses.reach(10, at(300), true);
    poses.finish();
    CHECK(near(poses.sample(9).position.x, 300));
}

template <int Hz>
void script_at(uint64_t tick, Input& input) {
    long_run_script(tick * 60 / Hz, input);
}

struct RenderMode {
    const char* name;
    int sim_hz;
    double frame_hz;
    AgreedStep step;
    bool replicate = false;
    PredictionPolicy policy = PredictionPolicy::Full;
    unsigned budget = 512;
    unsigned delay = 4;
    bool smooth = true;
};

// How evenly vehicles moved from one drawn frame to the next.
struct RenderRun {
    std::string trace;
    std::vector<Vec2> view;
    struct Track {
        Vec2 position{}, step{}, simulated{};
        std::array<real_t, 2> facing{}, turn{};  // hull, then turret
        int frames = 0;
    };
    struct Total {
        real_t worst_step = 0;
        double change_squared = 0;
        int changes = 0;
        std::array<real_t, 2> worst_turn{};  // radians in one frame
        std::array<double, 2> turn_change_squared{};
        double roughness() const { return changes > 0 ? std::sqrt(change_squared / changes) : 0; }
        double turn_roughness(size_t part) const {
            return changes > 0 ? std::sqrt(turn_change_squared[part] / changes) : 0;
        }
    } p1, others;
    real_t worst_backward = 0;  // P1, which only ever drives forward
    // Frames where P1 stood still on screen although it was driving.
    int stalled = 0, driving = 0;
    double predicted_age = 0, snapshot_age = 0;  // milliseconds, mean
    bool went_back = false;

    void print(const char* name) const {
        std::printf("%s: P1 worst step %.2f px, roughness %.2f, stood still %d of %d driving frames | "
                    "others worst %.2f, roughness %.2f | shown %.1f ms late",
                    name, static_cast<double>(p1.worst_step), p1.roughness(), stalled, driving,
                    static_cast<double>(others.worst_step), others.roughness(), predicted_age);
        if (snapshot_age > 0) std::printf(", from snapshots %.1f ms", snapshot_age);
        constexpr double kDegrees = 57.29578;
        for (const auto& [who, total] : {std::pair{"P1", &p1}, std::pair{"others", &others}}) {
            std::printf("\n        %s hull worst turn %.2f deg, roughness %.2f; turret %.2f, %.2f", who,
                        static_cast<double>(total->worst_turn[0]) * kDegrees, total->turn_roughness(0) * kDegrees,
                        static_cast<double>(total->worst_turn[1]) * kDegrees, total->turn_roughness(1) * kDegrees);
        }
        std::printf("\n");
    }
};

RenderRun run_rendered(const char* resources, const RenderMode& mode, bool interpolate) {
    ReplicationOptions options;
    options.policy = mode.policy;
    options.budget = mode.budget;
    options.delay = mode.delay;
    options.interpolate = mode.policy == PredictionPolicy::Local;
    std::vector<TownInputs> tape;
    CoopRun co(resources, mode.step, true, tape, true, false, mode.replicate ? &options : nullptr, mode.sim_hz);
    RenderRun run;
    if (!co.crew) return run;
    co.session->script = mode.sim_hz == 20 ? script_at<20> : mode.sim_hz == 30 ? script_at<30> : long_run_script;
    co.session->set_smoothing({mode.smooth, 20, 10});
    co.session->set_render_interpolation(interpolate);
    std::map<int, RenderRun::Track> tracks;
    const int frames = static_cast<int>(25 * mode.frame_hz);
    double last_render = 0;
    int moving = 0;
    for (int i = 0; i < frames; ++i) {
        const int ticks = static_cast<int>(co.tree.get_physics_tick());
        co.tree.advance(1.0 / mode.frame_hz);
        const bool ticked = static_cast<int>(co.tree.get_physics_tick()) != ticks;
        const double fraction = co.tree.get_physics_interpolation_fraction();
        const double tick_ms = 1000.0 / mode.sim_hz;
        const double render = co.session->get_render_tick();
        run.went_back = run.went_back || render < last_render;
        last_render = render;
        const double now = static_cast<double>(co.tree.get_physics_tick()) + fraction;
        run.predicted_age += (interpolate ? now - render : fraction) * tick_ms;
        if (options.interpolate) run.snapshot_age += (now - co.session->replication()->get_view_tick()) * tick_ms;
        for (Node* node : co.tree.get_nodes_in_group("vehicles")) {
            const auto* body = as_controlled_vehicle(node);
            const bool own = node->is_in_group("players") && !node->is_in_group("wingman");
            run.view.push_back(body->position);
            RenderRun::Track& track = tracks[body->get_owner_id()];
            const Vec2 drawn = body->get_drawn_pose().position;
            const Vec2 step = drawn - track.position;
            if (step.length() > 100) track.frames = 0;  // a respawn, or a new vehicle
            RenderRun::Total& total = own ? run.p1 : run.others;
            if (track.frames > 0) total.worst_step = std::max(total.worst_step, step.length());
            if (track.frames > 1) {
                total.change_squared += static_cast<double>((step - track.step).dot(step - track.step));
                ++total.changes;
            }
            const VisualPose pose = body->get_drawn_pose();
            const std::array<real_t, 2> facing{pose.heading, pose.turret_heading};
            for (size_t part = 0; part < facing.size(); ++part) {
                const real_t turn = std::remainder(facing[part] - track.facing[part], 2 * 3.14159265f);
                if (track.frames > 0) total.worst_turn[part] = std::max(total.worst_turn[part], std::fabs(turn));
                if (track.frames > 1) {
                    const double change = static_cast<double>(turn - track.turn[part]);
                    total.turn_change_squared[part] += change * change;
                }
                track.turn[part] = turn;
            }
            track.facing = facing;
            if (own) {
                // Driving: the last tick moved it, and so has this one.
                if (ticked) moving = (body->position - track.simulated).length() > 0.5f ? moving + 1 : 0;
                if (moving >= 2 && track.frames > 1) {
                    ++run.driving;
                    if (step.length() < 0.01f) ++run.stalled;
                    const real_t heading = body->shown(body->heading);
                    const real_t back = -step.dot({std::cos(heading), std::sin(heading)});
                    run.worst_backward = std::max(run.worst_backward, back);
                }
                if (ticked) track.simulated = body->position;
            }
            track.position = drawn;
            track.step = step;
            ++track.frames;
        }
    }
    run.predicted_age /= frames;
    run.snapshot_age /= frames;
    co.check_rollback();
    run.trace = co.trace.bytes;
    return run;
}

// Drawing between ticks changes what is drawn and nothing else.
void test_render_interpolation(const char* resources) {
    constexpr auto kFixed = AgreedStep::Fixed;
    constexpr auto kLocal = PredictionPolicy::Local;
    const RenderMode modes[] = {
        {"predict no delay, sim 60, 60 fps", 60, 60, AgreedStep::Normal},
        {"predict no delay, sim 60, 144 fps", 60, 144, AgreedStep::Normal},
        {"predict fixed, sim 60, 144 fps", 60, 144, kFixed},
        {"predict no delay, sim 20, 60 fps", 20, 60, AgreedStep::Normal},
        {"predict fixed, sim 20, 60 fps", 20, 60, kFixed},
        {"replicate no delay, sim 20, 60 fps", 20, 60, AgreedStep::Normal, true},
        {"replicate full, sim 60, 144 fps", 60, 144, kFixed, true},
        {"replicate reduced, sim 60, 144 fps", 60, 144, kFixed, true, PredictionPolicy::Reduced},
        {"replicate p1, sim 60, 60 fps", 60, 60, kFixed, true, kLocal, 512, 6},
        {"replicate p1, sim 20, 60 fps", 20, 60, kFixed, true, kLocal, 512, 2},
    };
    for (const RenderMode& mode : modes) {
        const RenderRun plain = run_rendered(resources, mode, false);
        const RenderRun smooth = run_rendered(resources, mode, true);
        CHECK(!smooth.trace.empty() && smooth.trace == plain.trace);
        CHECK(smooth.view == plain.view);
        plain.print(mode.name);
        smooth.print("    with --render-interp");
        CHECK(!smooth.went_back);
        CHECK(smooth.driving > 100);
        CHECK(smooth.worst_backward < 0.05f);
        // P1's turret is fixed forward, so it never turns without the hull,
        // not even when P1 is destroyed and starts again.
        for (const RenderRun* run : {&plain, &smooth}) {
            CHECK(std::fabs(run->p1.worst_turn[1] - run->p1.worst_turn[0]) < 1e-3f);
        }
        if (mode.frame_hz > mode.sim_hz) {
            CHECK(plain.stalled > smooth.driving / 4 && smooth.stalled <= smooth.driving / 100);
            CHECK(smooth.p1.roughness() < plain.p1.roughness() / 2);
            // Turning is drawn between ticks too, hull and turret.
            for (size_t part = 0; part < 2; ++part) {
                CHECK(smooth.p1.turn_roughness(part) < plain.p1.turn_roughness(part) / 2);
            }
        }
    }
}

// P1 drives a little way, is destroyed and starts again. The start is near
// enough to glide to, so only the respawn itself says not to.
void test_respawn_is_not_smoothed(const char* resources) {
    for (const bool replicate : {false, true}) {
        std::vector<TownInputs> tape(400);
        for (int i = 0; i < 12; ++i) tape[static_cast<size_t>(i)][0].drive = 1;
        ReplicationOptions options;
        CoopRun co(resources, AgreedStep::Fixed, true, tape, false, false, replicate ? &options : nullptr);
        co.session->set_smoothing({true});
        if (replicate) co.advance();  // creates the server
        const ControlledVehicle* tank = co.tank("You");
        SceneTree& authority = replicate ? co.session->replication()->server() : co.tree;
        ControlledVehicle* enemy = add_enemy_tank_ahead(authority, 220.0f);
        if (!tank || !enemy) return;
        CHECK(enemy->set("shell_damage", Value::of(200.0)));
        const Vec2 start = tank->position;
        real_t away = 0;
        bool respawned = false;
        for (int i = 0; i < 390 && !respawned; ++i) {
            const Vec2 before = tank->position;
            co.advance();
            away = std::max(away, (tank->position - start).length());
            if ((before - tank->position).length() > 10) {
                respawned = true;
                CHECK(tank->get_drawn_pose().position == tank->position);
                CHECK(tank->get_drawn_pose().heading == tank->heading);
            }
        }
        CHECK(respawned);
        CHECK(away > 15 && away < tank->smoother.snap_distance);
        co.check_rollback();
    }
}

void test_replication(const char* resources) {
    constexpr unsigned ticks = 1500;
    std::vector<TownInputs> tape;
    CoopRun base(resources, AgreedStep::Normal, false, tape, true);
    base.session->script = long_run_script;
    for (unsigned i = 0; i < ticks; ++i) base.advance();
    CHECK(tape.size() == ticks && !base.trace.bytes.empty());

    // Live P2 chooses its own goal. Repeat the same server decisions with
    // both predictors, including the first junction before enemies spawn.
    std::vector<TownInputs> with_order, repeated;
    ReplicationOptions ai;
    ai.send_hz = 5;
    CoopRun follow(resources, AgreedStep::Fixed, true, with_order, true, false, &ai);
    ai.use_intent = false;
    CoopRun repeat(resources, AgreedStep::Fixed, true, repeated, true, false, &ai);
    bool changed_path = false;
    for (int i = 0; i < 140; ++i) {
        follow.advance();
        repeat.advance();
        if (follow.tank("Wingman")->position != repeat.tank("Wingman")->position) changed_path = true;
    }
    CHECK(changed_path && follow.trace.bytes == repeat.trace.bytes);
    CHECK(follow.session->replication()->stats().orders > 0 && repeat.session->replication()->stats().orders == 0);
    CHECK(follow.session->replication()->stats().bytes == repeat.session->replication()->stats().bytes);

    // P1 shows a predicted shot once. The held P2 only fires on delivery.
    std::vector<TownInputs> firing(12);
    firing[0][0].fire = firing[0][1].fire = true;
    ReplicationOptions effects;
    effects.policy = PredictionPolicy::Local;
    CoopRun fx(resources, AgreedStep::Fixed, true, firing, false, false, &effects);
    for (int i = 0; i < 12; ++i) fx.advance();
    auto* layer = static_cast<CosmeticLayer*>(fx.tree.cosmetic_root);
    CHECK(layer && layer->presented_shots == 1 && layer->late_shots == 1);

    // A new layout replaces all old counterparts. Restart begins a fresh
    // session, including the delayed input queue and the server.
    auto& tour = fx.session->replication()->server();
    find_score(&tour)->score = 123;
    find_match(&tour)->win();
    for (int i = 0; i < 135; ++i) fx.advance();
    CHECK(town_index(tour) == 1 && town_index(fx.tree) == 1);
    CHECK(find_score(&fx.tree)->score == 123 && fx.tree.get_nodes_in_group("players").size() == 2);
    fx.tree.reload_current_scene();
    fx.advance();
    fx.advance();
    CHECK(town_index(fx.tree) == 0 && town_index(fx.session->replication()->server()) == 0);
    CHECK(fx.session->get_agreed_tick() == 0 && fx.session->replication()->stats().creates == 2);
    fx.check_rollback();

    // Two instances of one scene. A tiny budget defers the survivor
    // even when destruction and a fresh creation must both get through.
    ReplicationOptions tiny;
    tiny.budget = 16;
    tiny.send_hz = 60;
    tiny.policy = PredictionPolicy::Local;
    CoopRun life(resources, AgreedStep::Normal, true, tape, false, false, &tiny);
    life.advance();
    auto& authority = life.session->replication()->server();
    Node* arena = authority.get_nodes_in_group("vehicle_world").front();
    auto spawn = [&](Vec2 at) {
        const char* path = "res://scenes/units/buggy.scene";
        SceneError error;
        auto unit = authority.instantiate(path, &error);
        CHECK(unit && unit->set("position", Value::of(at)));
        Node* player = arena->add_child(std::move(unit));
        as_controlled_vehicle(player->get_node("Body"))->unit_scene = path;
        return player;
    };
    Node* first = spawn({120, 80});
    spawn({300, 80});
    life.advance();
    auto vehicles = life.tree.get_nodes_in_group("vehicles");
    CHECK(vehicles.size() == 4);
    if (vehicles.size() != 4) return;
    // Packet order can differ from the server's creation order.
    auto* left = as_controlled_vehicle(vehicles[2]);
    auto* right = as_controlled_vehicle(vehicles[3]);
    if (left->position.x > right->position.x) std::swap(left, right);
    const int retired = left->get_owner_id();
    const auto* survivor = right;
    const Vec2 held_position = survivor->position;
    arena->remove_child(first);
    spawn({520, 80});
    life.advance();
    vehicles = life.tree.get_nodes_in_group("vehicles");
    CHECK(vehicles.size() == 4 && vehicles[2] == survivor && survivor->position == held_position);
    CHECK(as_controlled_vehicle(vehicles.back())->get_owner_id() != retired);
    CHECK(life.session->replication()->stats().creates == 5 && life.session->replication()->stats().removes == 1);
    life.check_rollback();

    // At one send per second a held teammate must stay at its received
    // position even though the authoritative tank moves in between packets.
    ReplicationOptions held;
    held.policy = PredictionPolicy::Local;
    held.send_hz = 1;
    CoopRun check(resources, AgreedStep::Fixed, true, tape, false, false, &held);
    check.advance();
    auto& server = check.session->replication()->server();
    auto* remote = as_controlled_vehicle(server.get_nodes_in_group("wingman").front());
    auto* copy = check.tank("Wingman");
    CHECK(remote && copy && remote != copy && &server.physics_space() != &check.tree.physics_space());
    const Vec2 initial = copy->position;
    for (int i = 1; i < 63; ++i) check.advance();
    CHECK(copy->position == initial && remote->position != initial);
    check.advance();
    CHECK(copy->position == remote->position && copy->position != initial);

    for (const auto policy : {PredictionPolicy::Full, PredictionPolicy::Local,
                              PredictionPolicy::Distance, PredictionPolicy::Reduced}) {
        uint64_t bytes = 0;
        uint64_t rewinds = 0;
        for (const bool all : {false, true}) {
            ReplicationOptions opts;
            opts.policy = policy;
            opts.budget = 160;
            opts.rewind_all = all;
            opts.delay = 16;
            CoopRun co(resources, AgreedStep::Fixed, true, tape, false, false, &opts);
            for (unsigned i = 0; i < ticks + opts.delay; ++i) co.advance();
            const auto& stats = co.session->replication()->stats();
            CHECK(co.session->get_agreed_tick() == ticks);
            CHECK(co.trace.bytes == base.trace.bytes);
            CHECK(!co.tree.is_quitting());
            CHECK(stats.creates >= 4 && stats.removes >= 1 && stats.deferred > 0);
            CHECK(stats.checkpoint_bytes > 0 && stats.orders > 0);
            CHECK((stats.half_steps > 0) == (policy == PredictionPolicy::Reduced));
            CHECK(stats.bytes <= opts.budget * stats.packets + stats.peak_packet);
            if (all) {
                CHECK(stats.bytes == bytes);
                if (policy == PredictionPolicy::Full) CHECK(stats.rewinds > rewinds);
            }
            bytes = stats.bytes;
            rewinds = stats.rewinds;
            co.check_rollback();
            std::printf("policy %d all %d: bytes %llu checkpoint %zu steps %llu rewinds %llu worst %.1f us\n",
                        static_cast<int>(policy), all, static_cast<unsigned long long>(bytes), stats.checkpoint_bytes,
                        static_cast<unsigned long long>(stats.steps), static_cast<unsigned long long>(rewinds), stats.worst_us);
        }
    }
    ReplicationOptions jitter;
    jitter.use_intent = false;
    CoopRun co(resources, AgreedStep::Jitter, true, tape, false, false, &jitter);
    for (unsigned i = 0; i < ticks; ++i) co.advance();
    CHECK(co.trace.bytes == base.trace.bytes);
    CHECK(co.session->replication()->stats().orders == 0);
    co.check_rollback();
}

// Friendly collision: P2 waits across the bottom road and pulls away just
// before P1 reaches it. Agreed, they never touch. Predicted with P2's last
// agreed input (still waiting), P1 runs into it and is corrected when
// P2's real input arrives.
void test_friendly_collision_correction(const char* resources) {
    constexpr int ticks = 70;
    std::vector<TownInputs> tape(ticks);
    for (int t = 0; t < ticks; ++t) {
        tape[t][0] = {t < 31 ? 1.0f : 0.0f, t >= 34 ? 1.0f : 0.0f, false};
        tape[t][1] = {t < 31 ? 1.0f : 0.0f, t >= 43 ? 1.0f : 0.0f, false};
    }
    std::vector<real_t> agreed_x;
    std::string baseline;
    {
        CoopRun co(resources, AgreedStep::Normal, false, tape, false);
        if (!co.crew) return;
        for (int frame = 0; frame < ticks; ++frame) {
            co.advance();
            agreed_x.push_back(co.tank("You")->position.x);
        }
        baseline = co.trace.bytes;
    }
    CoopRun co(resources, AgreedStep::Fixed, true, tape, false);
    if (!co.crew) return;
    int corrected = 0;
    for (int frame = 0; frame < ticks + 4; ++frame) {
        co.advance();
        // After a frame, P1 is shown as predicted through this local tick.
        if (frame < ticks && agreed_x[frame] - co.tank("You")->position.x > 1.0f) ++corrected;
    }
    CHECK(corrected > 0);
    co.check_rollback();
    CHECK(co.trace.bytes == baseline);
    ReplicationOptions held;
    held.policy = PredictionPolicy::Local;
    held.send_hz = 60;
    CoopRun road(resources, AgreedStep::Fixed, true, tape, false, false, &held);
    bool blocked = false;
    for (int frame = 0; frame < ticks + 4; ++frame) {
        road.advance();
        if (frame < ticks && agreed_x[frame] - road.tank("You")->position.x > 1.0f) blocked = true;
    }
    CHECK(blocked && road.trace.bytes == baseline);
    CHECK(std::fabs(agreed_x.back() - road.tank("You")->position.x) < 0.01f);
    road.check_rollback();
    std::printf("friendly collision: P1 shown blocked on %d predicted frames\n", corrected);
}

// Exercise the real input collector during a stall, independent of P2.
// The release before catch-up must not erase or repeat the earlier shot.
void test_live_stall(const char* resources) {
    NodeRegistry registry = make_registry();
    SceneTree tree;
    tree.registry = &registry;
    tree.res_root = resources;
    tree.get_root()->add_child<TownSession>(false, AgreedStep::Jitter);
    SceneError error;
    CHECK(tree.change_scene_now("res://scenes/townsweep.scene", &error));
    CHECK(tree.get_nodes_in_group("players").size() == 1);
    const double dt = tree.get_physics_delta();
    CHECK(tree.advance(dt) == 0);
    tree.input().press("fire");
    CHECK(tree.advance(dt) == 0);
    CHECK(count_bullets(tree.get_root()) == 0);
    tree.input().release("fire");
    CHECK(tree.advance(dt) == 3);
    CHECK(count_bullets(tree.get_root()) == 1);
    CHECK(tree.advance(3 * dt) == 3);
    CHECK(tree.get_physics_tick() == 6);
}

void test_town_tour(const char* resources) {
    NodeRegistry registry = make_registry();
    SceneTree tree;
    tree.registry = &registry;
    tree.res_root = resources;
    SceneError error;
    if (!tree.change_scene_now("res://scenes/townsweep.scene", &error)) {
        std::printf("FAIL tour load: %s\n", error.to_string().c_str());
        ++g_failures;
        return;
    }

    static constexpr const char* kSheet[] = {"town-sweep-blocks-88.png",
                                             "canal-district-blocks-88.png",
                                             "main-street-blocks-88.png"};
    static constexpr int kUnits[] = {12, 13, 15};
    static constexpr int kLives[] = {3, 2, 3};
    int total = 0;
    for (int town = 0; town < 3; ++town) {
        const auto arenas = tree.get_nodes_in_group("vehicle_world");
        CHECK(arenas.size() == 1);
        if (arenas.size() != 1) return;
        Node* arena = arenas.front();
        Node* human = arena->get_node("Crew/You");
        Match* match = find_match(&tree);
        Score* score = find_score(&tree);
        Lives* lives = find_lives(&tree);
        Events* events = find_events(&tree);
        CHECK(human && match && score && lives && events);
        if (!human || !match || !score || !lives || !events) return;
        CHECK(match->is_playing() && score->score == total * 100 && lives->lives == kLives[town]);
        CHECK(find_player_health(&tree) && find_player_health(&tree)->health == 100);
        CHECK(tree.get_nodes_in_group("players").size() == 1);
        Node* tile = arena->get_node("Block1/Sprite");
        CHECK(tile && tile->as_sprite2d() &&
              tile->as_sprite2d()->texture == std::string("res://assets/sprites/") + kSheet[town]);
        CHECK((arena->get_node("Landmark") != nullptr) == (town != 0));

        if (town == 0) {
            // Shots must belong to the retiring arena, not the tour itself.
            tree.input().press("fire");
            step_ticks(tree, 1);
            tree.input().release("fire");
            CHECK(count_bullets(arena) == 1 && tree.get_current_scene()->get_node("Bullet") == nullptr);
            lives->lose_life();
            lives->lose_life();
        }

        // Let each configured spawn and clear delay run, but remove enemies
        // via the normal destruction event rather than automating combat.
        int defeated = 0;
        for (int tick = 0; tick < 2400 && match->is_playing(); ++tick) {
            for (Node* unit : tree.get_nodes_in_group("participants")) {
                if (unit == human) continue;
                UnitDestroyed event;
                event.victim_id = combat_player_id(*unit);
                event.attacker_team = 0;
                event.points = 100;
                events->unit_destroyed.emit(event);
                unit->queue_free();
                ++defeated;
            }
            step_ticks(tree, 1);
        }
        total += defeated;
        CHECK(defeated == kUnits[town] && score->score == total * 100);
        CHECK(match->phase == Match::Phase::Won);
        if (match->phase != Match::Phase::Won) return;

        if (town < 2) {
            CHECK(match->banner() == "TOWN CLEAR" && !match->auto_reload);
            std::string next_status = "town " + std::to_string(town + 2) + "/3 ";
            bool advanced = false;
            for (int tick = 0; tick < 150 && !advanced; ++tick) {
                step_ticks(tree, 1);
                for (const HudStatus* status : find_hud_status(&tree)) {
                    if (status->summary_text().starts_with(next_status)) advanced = true;
                }
            }
            CHECK(advanced);
            if (!advanced) return;
        } else {
            CHECK(match->banner() == "TOUR CLEAR" && match->auto_reload);
        }
    }

    for (int frame = 0; frame < 70; ++frame) tree.advance(tree.get_physics_delta());
    tree.input().press("restart");
    tree.advance(tree.get_physics_delta());
    tree.input().release("restart");
    CHECK(find_match(&tree) && find_match(&tree)->is_playing());
    CHECK(find_score(&tree) && find_score(&tree)->score == 0);
    CHECK(find_lives(&tree) && find_lives(&tree)->lives == 3);
    CHECK(tree.get_current_scene()->get_node("TownSweep/Block1/Sprite") != nullptr);

    // A loss in an intermediate town must still allow replaying the tour.
    if (auto* lives = find_lives(&tree)) {
        for (int i = 0; i < 3; ++i) lives->lose_life();
    }
    CHECK(find_match(&tree) && find_match(&tree)->phase == Match::Phase::Lost);
    for (int frame = 0; frame < 70; ++frame) tree.advance(tree.get_physics_delta());
    CHECK(find_match(&tree) && find_match(&tree)->auto_reload);
    tree.input().press("restart");
    tree.advance(tree.get_physics_delta());
    tree.input().release("restart");
    CHECK(find_match(&tree) && find_match(&tree)->is_playing());
    CHECK(find_lives(&tree) && find_lives(&tree)->lives == 3);
}

class DelayedConnection final : public Connection {
public:
    DelayedConnection(std::unique_ptr<Connection> inner, uint64_t delay_ticks)
        : inner_(std::move(inner)), delay_(delay_ticks) {}

    void step() { ++tick_; }

    State get_state() const override {
        return inner_ ? inner_->get_state() : State::Closed;
    }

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
            inbound_.push_back({tick_ + delay_, Delivery::Reliable, std::move(msg)});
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
    std::deque<Queued> outbound_;
    std::deque<Queued> inbound_;
};

void run_town_net_tests(const char* resources) {
    const NodeRegistry reg = make_registry();
    auto find_slot_tank = [](SceneTree& tree, int slot) -> ControlledVehicle* {
        const auto crews = tree.get_nodes_in_group("town_crew");
        if (crews.empty()) return nullptr;
        return as_controlled_vehicle(crews.front()->get_node(slot == 0 ? "You/Tank" : "Wingman/Tank"));
    };

    // Test A: TownServer + virtual P1 + virtual P2
    {
        ReplicationOptions opts;
        TownServer server(opts);
        ConnectionPair p1_pair = create_virtual_connection_pair();
        ConnectionPair p2_pair = create_virtual_connection_pair();

        SceneTree c1_tree;
        c1_tree.registry = &reg;
        c1_tree.res_root = resources;
        c1_tree.get_root()->add_child<TownCoopConfig>(2, false);
        c1_tree.get_root()->add_child<CosmeticLayer>();
        SceneError err;
        CHECK(c1_tree.change_scene_now("res://scenes/townsweep.scene", &err));

        SceneTree c2_tree;
        c2_tree.registry = &reg;
        c2_tree.res_root = resources;
        c2_tree.get_root()->add_child<TownCoopConfig>(2, false);
        c2_tree.get_root()->add_child<CosmeticLayer>();
        CHECK(c2_tree.change_scene_now("res://scenes/townsweep.scene", &err));

        CHECK(server.start(c1_tree, 2));
        CHECK(server.add_client(0, std::move(p1_pair.a)));
        CHECK(server.add_client(1, std::move(p2_pair.a)));

        Connection* c2_conn = p2_pair.b.get();
        TownClient c1(std::move(p1_pair.b));
        TownClient c2(std::move(p2_pair.b));

        ControlledVehicle* srv_p1 = find_slot_tank(server.world(), 0);
        ControlledVehicle* srv_p2 = find_slot_tank(server.world(), 1);
        ControlledVehicle* c1_p1 = find_slot_tank(c1_tree, 0);
        ControlledVehicle* c2_p2 = find_slot_tank(c2_tree, 1);
        CHECK(srv_p1 && srv_p2 && c1_p1 && c2_p2);
        if (!srv_p1 || !srv_p2 || !c1_p1 || !c2_p2) return;
        const Vec2 p1_start = srv_p1->position;
        const Vec2 p2_start = srv_p2->position;

        for (int tick = 0; tick < 240; ++tick) {
            if (tick < 120) {
                c1_tree.input().press("move_up");
                c1_tree.input().press("fire");
                c2_tree.input().press("move_up");
                c2_tree.input().press("move_right");
                c2_tree.input().press("fire");
            } else {
                c1_tree.input().release("move_up");
                c1_tree.input().release("fire");
                c2_tree.input().release("move_up");
                c2_tree.input().release("move_right");
                c2_tree.input().release("fire");
            }
            server.step_tick();
            c1.advance_tick(c1_tree);
            c2.advance_tick(c2_tree);
        }

        CHECK(c1.is_welcomed() && c1.get_local_slot() == 0);
        CHECK(c2.is_welcomed() && c2.get_local_slot() == 1);
        CHECK((srv_p1->position - p1_start).length() > 10.0f);
        CHECK((srv_p2->position - p2_start).length() > 10.0f);
        CHECK((c1_p1->position - srv_p1->position).length() < 1.0f);
        CHECK((c2_p2->position - srv_p2->position).length() < 1.0f);
        CHECK(c1.get_creates() >= 2 && c2.get_creates() >= 2);
        CHECK(server.stats().packets > 0 && server.stats().bytes > 0);

        // Disconnecting P2 lets P1 and server keep running cleanly.
        c2_conn->close();
        c2.advance_tick(c2_tree);
        for (int tick = 0; tick < 30; ++tick) {
            server.step_tick();
            c1.advance_tick(c1_tree);
        }
        CHECK(server.connected_client_count() == 1);
        CHECK(c1.is_connected());
    }

    // Test B: Delayed P2 connection (4 ticks each way -> predicts ahead, then converges).
    {
        ReplicationOptions opts;
        TownServer server(opts);
        ConnectionPair p1_pair = create_virtual_connection_pair();
        ConnectionPair p2_pair = create_virtual_connection_pair();
        auto delayed_srv_ptr = std::make_unique<DelayedConnection>(std::move(p2_pair.a), 2);
        auto delayed_cli_ptr = std::make_unique<DelayedConnection>(std::move(p2_pair.b), 2);
        DelayedConnection* delayed_srv = delayed_srv_ptr.get();
        DelayedConnection* delayed_cli = delayed_cli_ptr.get();

        SceneTree c1_tree;
        c1_tree.registry = &reg;
        c1_tree.res_root = resources;
        c1_tree.get_root()->add_child<TownCoopConfig>(2, false);
        c1_tree.get_root()->add_child<CosmeticLayer>();
        SceneError err;
        CHECK(c1_tree.change_scene_now("res://scenes/townsweep.scene", &err));

        SceneTree c2_tree;
        c2_tree.registry = &reg;
        c2_tree.res_root = resources;
        c2_tree.get_root()->add_child<TownCoopConfig>(2, false);
        c2_tree.get_root()->add_child<CosmeticLayer>();
        CHECK(c2_tree.change_scene_now("res://scenes/townsweep.scene", &err));

        CHECK(server.start(c1_tree, 2));
        CHECK(server.add_client(0, std::move(p1_pair.a)));
        CHECK(server.add_client(1, std::move(delayed_srv_ptr)));

        TownClient c1(std::move(p1_pair.b));
        TownClient c2(std::move(delayed_cli_ptr));

        ControlledVehicle* srv_p2 = find_slot_tank(server.world(), 1);
        ControlledVehicle* c2_p2 = find_slot_tank(c2_tree, 1);
        CHECK(srv_p2 && c2_p2);
        if (!srv_p2 || !c2_p2) return;
        const Vec2 p2_start = srv_p2->position;

        // Pump Welcome through the 4-tick delay before driving.
        for (int i = 0; i < 6; ++i) {
            delayed_srv->step();
            delayed_cli->step();
            server.step_tick();
            c1.advance_tick(c1_tree);
            c2.advance_tick(c2_tree);
        }
        CHECK(c2.is_welcomed());

        bool saw_prediction_ahead = false;
        c2_tree.input().press("move_up");
        for (int i = 0; i < 60; ++i) {
            delayed_srv->step();
            delayed_cli->step();
            server.step_tick();
            c1.advance_tick(c1_tree);
            c2.advance_tick(c2_tree);
            const float client_dist = (c2_p2->position - p2_start).length();
            const float srv_dist = (srv_p2->position - p2_start).length();
            if (client_dist > srv_dist + 0.5f) saw_prediction_ahead = true;
        }
        CHECK(saw_prediction_ahead);

        c2_tree.input().release("move_up");
        for (int i = 0; i < 60; ++i) {
            delayed_srv->step();
            delayed_cli->step();
            server.step_tick();
            c1.advance_tick(c1_tree);
            c2.advance_tick(c2_tree);
        }
        CHECK((c2_p2->position - srv_p2->position).length() < 1.0f);
    }

    // Test C: Full ServerSession + TownNetSession room -> match -> return lifecycle.
    {
        NodeRegistry net_reg = make_registry();
        register_menu_types(net_reg);
        net_reg.add<RoomScreenStub>("RoomScreen");

        const std::filesystem::path dir = std::filesystem::path(resources) / "test-tmp/town-net-lifecycle";
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
        std::filesystem::create_directories(dir, ec);
        const std::string host_cred = (dir / "host-cred").string();
        const std::string c2_cred = (dir / "c2-cred").string();
        const std::string c3_cred = (dir / "c3-cred").string();
        CHECK(write_credential(host_cred, Credential{"https://service.test", "p_host", "Host", "p_host.r.s.t"}));
        CHECK(write_credential(c2_cred, Credential{"https://service.test", "p_c2", "ClientTwo", "p_c2.r.s.t"}));
        CHECK(write_credential(c3_cred, Credential{"https://service.test", "p_c3", "ClientThree", "p_c3.r.s.t"}));

        RoomHttp host_http, c2_http, c3_http;
        OnlineAccount host_acc(&host_http, host_cred);
        OnlineAccount c2_acc(&c2_http, c2_cred);
        OnlineAccount c3_acc(&c3_http, c3_cred);
        host_acc.load();
        c2_acc.load();
        c3_acc.load();
        FixedLocalIpProvider ip("192.168.1.10");
        RoomConnections factory;

        SceneTree host_tree;
        host_tree.registry = &net_reg;
        host_tree.res_root = resources;
        host_tree.online = &host_acc;
        ServerSession* host_session = host_tree.get_root()->add_child<ServerSession>(host_acc, &ip, &factory);
        host_tree.server_session = host_session;
        TownNetSession* host_net = host_tree.get_root()->add_child<TownNetSession>();

        SceneTree c2_tree;
        c2_tree.registry = &net_reg;
        c2_tree.res_root = resources;
        c2_tree.online = &c2_acc;
        ServerSession* c2_session = c2_tree.get_root()->add_child<ServerSession>(c2_acc, &ip, &factory);
        c2_tree.server_session = c2_session;
        TownNetSession* c2_net = c2_tree.get_root()->add_child<TownNetSession>();

        // A third room member: Town Sweep has two seats, so the host must
        // refuse it rather than evict the second player.
        SceneTree c3_tree;
        c3_tree.registry = &net_reg;
        c3_tree.res_root = resources;
        c3_tree.online = &c3_acc;
        ServerSession* c3_session = c3_tree.get_root()->add_child<ServerSession>(c3_acc, &ip, &factory);
        c3_tree.server_session = c3_session;
        TownNetSession* c3_net = c3_tree.get_root()->add_child<TownNetSession>();

        SceneError err;
        CHECK(host_tree.change_scene_now("res://scenes/menu.scene", &err));
        CHECK(c2_tree.change_scene_now("res://scenes/room.scene", &err));
        CHECK(c3_tree.change_scene_now("res://scenes/room.scene", &err));

        host_session->start_hosting(4);
        host_tree.advance(host_tree.get_physics_delta());
        host_acc.wait();
        host_tree.advance(host_tree.get_physics_delta());

        c2_session->refresh_servers();
        c2_tree.advance(c2_tree.get_physics_delta());
        c2_acc.wait();
        c2_tree.advance(c2_tree.get_physics_delta());
        CHECK(c2_session->join_server(0));
        for (int i = 0; i < 4; ++i) {
            host_tree.advance(host_tree.get_physics_delta());
            c2_tree.advance(c2_tree.get_physics_delta());
        }
        CHECK(host_session->get_members().size() == 2 && c2_session->get_members().size() == 2);

        c3_session->refresh_servers();
        c3_tree.advance(c3_tree.get_physics_delta());
        c3_acc.wait();
        c3_tree.advance(c3_tree.get_physics_delta());
        CHECK(c3_session->join_server(0));
        for (int i = 0; i < 4; ++i) {
            host_tree.advance(host_tree.get_physics_delta());
            c2_tree.advance(c2_tree.get_physics_delta());
            c3_tree.advance(c3_tree.get_physics_delta());
        }
        CHECK(host_session->get_members().size() == 3 && c3_session->get_members().size() == 3);

        // Host enters Town Sweep -> Clients 2 and 3 pulled in -> all activate
        // TownNetSession; the host seats Client 2 and refuses Client 3.
        CHECK(host_tree.change_scene_now("res://scenes/townsweep.scene", &err));
        host_tree.advance(host_tree.get_physics_delta());
        c2_tree.advance(c2_tree.get_physics_delta());
        c3_tree.advance(c3_tree.get_physics_delta());
        CHECK(c2_tree.get_current_scene_path() == "res://scenes/townsweep.scene");
        CHECK(host_net->is_active() && c2_net->is_active());
        CHECK(host_net->host() && host_net->host()->slots().get_member(1) == "p_c2");
        for (int i = 0; i < 4; ++i) {
            host_tree.advance(host_tree.get_physics_delta());
            c2_tree.advance(c2_tree.get_physics_delta());
            c3_tree.advance(c3_tree.get_physics_delta());
        }
        CHECK(c3_tree.get_current_scene_path() == "res://scenes/room.scene");
        CHECK(!c3_net->is_active() && c3_tree.tick_driver == nullptr);
        CHECK(c3_session->is_in_room());
        CHECK(c2_net->client() && c2_net->client()->is_welcomed() && c2_net->client()->get_local_slot() == 1);
        CHECK(host_net->host()->slots().get_member(1) == "p_c2");

        // Client 3 asks to join the running match: still refused, nobody evicted.
        CHECK(c3_session->request_join_match());
        for (int i = 0; i < 6; ++i) {
            host_tree.advance(host_tree.get_physics_delta());
            c2_tree.advance(c2_tree.get_physics_delta());
            c3_tree.advance(c3_tree.get_physics_delta());
        }
        CHECK(c3_tree.get_current_scene_path() == "res://scenes/room.scene");
        CHECK(host_net->host()->slots().get_member(1) == "p_c2");
        CHECK(host_net->server() && host_net->server()->is_client_connected(1));

        ControlledVehicle* h_p1 = find_slot_tank(host_tree, 0);
        ControlledVehicle* c2_p2 = find_slot_tank(c2_tree, 1);
        CHECK(h_p1 && c2_p2);
        if (!h_p1 || !c2_p2) return;
        const Vec2 h_start = h_p1->position;
        const Vec2 c2_start = c2_p2->position;

        host_tree.input().press("move_up");
        c2_tree.input().press("move_up");
        for (int i = 0; i < 60; ++i) {
            host_tree.advance(host_tree.get_physics_delta());
            c2_tree.advance(c2_tree.get_physics_delta());
        }
        CHECK((h_p1->position - h_start).length() > 10.0f);
        CHECK((c2_p2->position - c2_start).length() > 10.0f);

        // Host returns to Menu -> Client 2 returns to Room, match cleans up, room stays connected.
        CHECK(host_tree.change_scene_now("res://scenes/menu.scene", &err));
        host_tree.advance(host_tree.get_physics_delta());
        c2_tree.advance(c2_tree.get_physics_delta());
        CHECK(c2_tree.get_current_scene_path() == "res://scenes/room.scene");
        CHECK(!host_net->is_active() && !c2_net->is_active());
        CHECK(host_tree.tick_driver == nullptr && c2_tree.tick_driver == nullptr);
        CHECK(host_tree.cosmetic_root == nullptr && c2_tree.cosmetic_root == nullptr);
        CHECK(host_session->is_in_room() && c2_session->is_in_room());

        host_session->shutdown();
        c2_session->shutdown();
        c3_session->shutdown();
        host_acc.wait();
        c2_acc.wait();
        c3_acc.wait();
        std::filesystem::remove_all(dir, ec);
    }

    // Test C2: a networked client shows a hit it only knows from a snapshot.
    {
        ReplicationOptions opts;
        TownServer server(opts);
        ConnectionPair pair = create_virtual_connection_pair();
        SceneTree view;
        view.registry = &reg;
        view.res_root = resources;
        view.get_root()->add_child<TownCoopConfig>(2, false);
        view.get_root()->add_child<CosmeticLayer>();
        SceneError err;
        CHECK(view.change_scene_now("res://scenes/townsweep.scene", &err));
        CHECK(server.start(view, 2));
        CHECK(server.add_client(0, std::move(pair.a)));
        TownClient client(std::move(pair.b));
        ControlledVehicle* target = add_enemy_tank_ahead(server.world(), 90.0f);
        int heard = 0;
        for (int i = 0; i < 60; ++i) {
            view.input().set_action_strength("fire", i == 5 ? 1.0f : 0.0f);
            view.audio().clear_pending();
            server.step_tick();
            client.advance_tick(view);
            if (has_sound(view, "res://assets/sfx/armour-hit.wav")) ++heard;
        }
        CHECK(target && target->get_health() == 3);
        CHECK(heard == 1);
    }

    // Test D: Late-Join Equivalence Test (Town 1 cleared -> Town 2 pickup removed -> Client B joins mid-match).
    {
        ReplicationOptions opts;
        TownServer server(opts);
        ConnectionPair p1_pair = create_virtual_connection_pair();
        ConnectionPair p2_pair = create_virtual_connection_pair();

        SceneTree cA_tree;
        cA_tree.registry = &reg;
        cA_tree.res_root = resources;
        cA_tree.get_root()->add_child<TownCoopConfig>(2, false);
        cA_tree.get_root()->add_child<CosmeticLayer>();
        SceneError err;
        CHECK(cA_tree.change_scene_now("res://scenes/townsweep.scene", &err));

        CHECK(server.start(cA_tree, 2));
        CHECK(server.add_client(0, std::move(p1_pair.a)));
        TownClient cA(std::move(p1_pair.b));

        ControlledVehicle* srv_p1 = find_slot_tank(server.world(), 0);
        CHECK(srv_p1 != nullptr);
        if (!srv_p1) return;

        // Fire a shot in Town 1 and defeat Town 1 enemies as P1 until Town 2 begins.
        cA_tree.input().press("fire");
        int defeated = 0;
        for (int tick = 0; tick < 2400 && town_index(server.world()) == 0; ++tick) {
            if (tick == 4) cA_tree.input().release("fire");
            const auto arenas = server.world().get_nodes_in_group("vehicle_world");
            if (!arenas.empty()) {
                Node* human = arenas.front()->get_node("Crew/You");
                Events* events = find_events(&server.world());
                Match* srv_match = find_match(&server.world());
                if (srv_match && srv_match->is_playing() && events) {
                    for (Node* unit : server.world().get_nodes_in_group("participants")) {
                        if (unit == human || unit->is_in_group("players") ||
                            unit->get_name() == "Wingman") {
                            continue;
                        }
                        UnitDestroyed ev;
                        ev.victim_id = combat_player_id(*unit);
                        ev.victim_team = 1;
                        ev.attacker_id = srv_p1->get_owner_id();
                        ev.attacker_team = 0;
                        ev.points = 100;
                        events->unit_destroyed.emit(ev);
                        unit->queue_free();
                        ++defeated;
                    }
                }
            }
            server.step_tick();
            cA.advance_tick(cA_tree);
        }
        CHECK(defeated > 0);
        CHECK(town_index(server.world()) == 1);
        for (int i = 0; i < 10 && town_index(cA_tree) != 1; ++i) {
            server.step_tick();
            cA.advance_tick(cA_tree);
        }
        CHECK(town_index(cA_tree) == 1);
        CHECK(town_results(server.world()).size() == 1);
        CHECK(town_results(cA_tree).size() == 1);
        if (town_results(cA_tree).size() == 1) {
            const TownResult& rA = town_results(cA_tree)[0];
            CHECK(rA.town_index == 0);
            CHECK(rA.title == "OLD TOWN");
            CHECK(rA.points_earned > 0);
            CHECK(rA.p1_kills == defeated);
            CHECK(rA.p2_kills == 0);
            CHECK(rA.duration_seconds > 0.0);
        }

        // Remove one authored pickup in Town 2 and let Client A receive the live update.
        const size_t initial_market_items = server.world().get_nodes_in_group("town_items").size();
        CHECK(initial_market_items > 0);
        if (initial_market_items > 0) {
            Node* item = server.world().get_nodes_in_group("town_items").front();
            item->get_parent()->remove_child(item);
        }
        for (int i = 0; i < 10; ++i) {
            server.step_tick();
            cA.advance_tick(cA_tree);
        }

        // Dynamically attach Client B mid-Town 2 via the exact same add_client path.
        SceneTree cB_tree;
        cB_tree.registry = &reg;
        cB_tree.res_root = resources;
        cB_tree.get_root()->add_child<TownCoopConfig>(2, false);
        cB_tree.get_root()->add_child<CosmeticLayer>();
        CHECK(cB_tree.change_scene_now("res://scenes/townsweep.scene", &err));
        cB_tree.audio().clear_pending();

        CHECK(server.add_client(1, std::move(p2_pair.a)));
        TownClient cB(std::move(p2_pair.b));

        for (int i = 0; i < 20; ++i) {
            server.step_tick();
            cA.advance_tick(cA_tree);
            cB.advance_tick(cB_tree);
            CHECK(!has_sound(cB_tree, "res://assets/sfx/item-get.wav"));
            cB_tree.audio().clear_pending();
        }

        // Late-Join Equivalence: Client B matches Client A on world, ledger, score, lives, items.
        CHECK(cB.is_welcomed() && cB.get_local_slot() == 1);
        CHECK(town_index(cB_tree) == 1);
        CHECK(town_results(cB_tree).size() == 1);
        if (town_results(cA_tree).size() == 1 && town_results(cB_tree).size() == 1) {
            const TownResult& rA = town_results(cA_tree)[0];
            const TownResult& rB = town_results(cB_tree)[0];
            CHECK(rB.town_index == rA.town_index);
            CHECK(rB.title == rA.title);
            CHECK(rB.points_earned == rA.points_earned);
            CHECK(rB.p1_kills == rA.p1_kills);
            CHECK(rB.p2_kills == rA.p2_kills);
            CHECK(near(rB.duration_seconds, rA.duration_seconds));
        }
        CHECK(find_score(&cB_tree)->score == find_score(&cA_tree)->score);
        CHECK(find_lives(&cB_tree)->lives == find_lives(&cA_tree)->lives);

        auto item_names = [](SceneTree& tree) {
            std::vector<std::string> names;
            for (const Node* n : tree.get_nodes_in_group("town_items")) {
                names.push_back(n->get_name());
            }
            std::sort(names.begin(), names.end());
            return names;
        };
        const auto itemsA = item_names(cA_tree);
        const auto itemsB = item_names(cB_tree);
        CHECK(itemsB == itemsA);
        CHECK(itemsB.size() + 1 == initial_market_items);

        // No stale Town 1 shots leaked onto Client B's cosmetic layer.
        CHECK(static_cast<CosmeticLayer*>(cB_tree.cosmetic_root)->late_shots == 0);

        // Client B immediately takes control of P2 and syncs across all three worlds.
        ControlledVehicle* srv_p2 = find_slot_tank(server.world(), 1);
        ControlledVehicle* cA_p2 = find_slot_tank(cA_tree, 1);
        ControlledVehicle* cB_p2 = find_slot_tank(cB_tree, 1);
        CHECK(srv_p2 && cA_p2 && cB_p2);
        if (!srv_p2 || !cA_p2 || !cB_p2) return;
        const Vec2 p2_start = srv_p2->position;
        cB_tree.input().press("move_up");
        for (int i = 0; i < 45; ++i) {
            server.step_tick();
            cA.advance_tick(cA_tree);
            cB.advance_tick(cB_tree);
        }
        CHECK((srv_p2->position - p2_start).length() > 10.0f);
        CHECK((cA_p2->position - p2_start).length() > 10.0f);
        CHECK((cB_p2->position - p2_start).length() > 10.0f);
    }
}

}  // namespace

int main(int argc, char** argv) {
    if (argc == 3 && std::string_view(argv[1]) == "--town-net") {
        run_town_net_tests(argv[2]);
        return g_failures == 0 ? 0 : 1;
    }
    if (argc == 3 && std::string_view(argv[1]) == "--town-replication") {
        test_replication(argv[2]);
        return g_failures == 0 ? 0 : 1;
    }
    if (argc == 3 && std::string_view(argv[1]) == "--smoothing-rates") {
        print_smoothing_rates(argv[2]);
        return g_failures == 0 ? 0 : 1;
    }
    if (argc == 3 && std::string_view(argv[1]) == "--town-smoothing") {
        test_visual_smoother();
        test_smoothing(argv[2]);
        test_respawn_is_not_smoothed(argv[2]);
        return g_failures == 0 ? 0 : 1;
    }
    if (argc == 3 && std::string_view(argv[1]) == "--interp-delays") {
        print_interp_delays(argv[2]);
        return g_failures == 0 ? 0 : 1;
    }
    if (argc == 3 && std::string_view(argv[1]) == "--town-interpolation") {
        test_snapshot_buffer();
        test_interpolation(argv[2]);
        return g_failures == 0 ? 0 : 1;
    }
    if (argc == 3 && std::string_view(argv[1]) == "--town-render") {
        test_tick_poses();
        test_render_interpolation(argv[2]);
        return g_failures == 0 ? 0 : 1;
    }
    if (argc == 3 && std::string_view(argv[1]) == "--town-coop") {
        test_coop_commands(argv[2]);
        test_each_hit_is_shown_once(argv[2]);
        test_live_stall(argv[2]);
        test_rollback_undoes_wrong_guesses(argv[2]);
        test_friendly_collision_correction(argv[2]);
        return g_failures == 0 ? 0 : 1;
    }
    if (argc == 3 && std::string_view(argv[1]) == "--town-autoplay") {
        test_town_autoplay(argv[2]);
        return g_failures == 0 ? 0 : 1;
    }
    if (argc == 3 && std::string_view(argv[1]) == "--town-tour") {
        test_town_tour(argv[2]);
        return g_failures == 0 ? 0 : 1;
    }
    if (argc != 1) return 2;
    test_weapon_mount_validation_and_refresh();
    test_two_vehicles_keep_independent_weapon_state();
    test_rapid_fire_speeds_subsequent_shots_without_cancelling_cooldown();
    test_powerup_collection_refresh_and_hud_timer();
    test_powerup_uncollected_expiry_and_ineligible_enemy();
    test_powerup_rejects_invalid_scene_properties();
    test_boost_clears_on_tank_respawn();
    test_weapon_id_attributed_on_kill();
    test_temporary_weapon_validation_and_restore();
    test_triple_shot_fires_symmetric_spread_and_restores();
    test_late_shot_keeps_original_weapon_id_after_expiry();
    test_rapid_fire_and_triple_shot_compose_and_clear_on_respawn();
    test_repair_powerup_heals_clamps_and_skips_full_health();
    test_town_sweep_bot_navigates_around_blocks_without_wall_hits();
    test_fixed_gun_bot_waits_for_an_enemy_to_cross();
    test_town_sweep_friendly_bots_do_not_deadlock_head_on();
    test_bot_without_nav_map_drives_direct_to_opponent();
    test_hud_device_prompts();
    test_town_sweep_sfx_triggers();
    test_match_music_lifecycle();

    if (g_failures > 0) {
        std::printf("%d combat test failure(s)\n", g_failures);
        return 1;
    }
    std::printf("all combat tests passed\n");
    return 0;
}

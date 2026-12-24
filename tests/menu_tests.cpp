// Menu navigation, page and utility actions, and BackNavigator tests.

#include <cstdio>
#include <deque>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <string>

#include "engine/canvas.h"
#include "engine/net/connection.h"
#include "engine/net/virtual_connection.h"
#include "engine/node2d.h"
#include "engine/online/credential.h"
#include "engine/online/local_ip.h"
#include "engine/online/online_account.h"
#include "engine/online/server_session.h"
#include "engine/physics/character_body_2d.h"
#include "engine/platform.h"
#include "engine/scene_file.h"
#include "engine/scene_tree.h"
#include "game/common.h"
#include "game/scenes.h"
#include "game/session.h"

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

struct RecordingCanvas : Canvas {
    struct TextCall {
        std::string text;
        Color color;
    };
    std::vector<TextCall> calls;
    int back_count() const {
        int count = 0;
        for (const auto& c : calls) if (c.text.find("BACK") != std::string::npos) ++count;
        return count;
    }
    void backend_fill_rect(Vec2, Vec2, Color) override {}
    void backend_line(Vec2, Vec2, Color) override {}
    void backend_fill_convex(const Vec2*, int, Color) override {}
    void backend_text(Vec2, std::string_view text, Color color, int) override {
        calls.push_back({std::string(text), color});
    }
    bool has_prefix(std::string_view prefix) const {
        for (const auto& c : calls) {
            if (c.text.rfind(prefix, 0) == 0) return true;
        }
        return false;
    }
    bool has_substring(std::string_view substr) const {
        for (const auto& c : calls) {
            if (c.text.find(substr) != std::string::npos) return true;
        }
        return false;
    }
    const Color* find_color(std::string_view exact) const {
        for (const auto& c : calls) {
            if (c.text == exact) return &c.color;
        }
        return nullptr;
    }
};

NodeRegistry make_registry() {
    NodeRegistry registry;
    register_engine_types(registry);
    register_common_types(registry);
    register_side_types(registry);
    register_input_types(registry);
    register_menu_types(registry);
    register_online_types(registry);
    register_servers_types(registry);
    register_room_types(registry);
    register_wheels_up_types(registry);
    register_wheels_up_escape_types(registry);
    register_wheels_up_pursuit_types(registry);
    register_afterparty_types(registry);
    return registry;
}

void tap(SceneTree& tree, const char* action) {
    tree.input().press(action);
    tree.advance(tree.get_physics_delta());
    tree.input().release(action);
    tree.advance(tree.get_physics_delta());
}

void test_menu_launch_and_back_navigation() {
    const NodeRegistry reg = make_registry();
    const char* dummy_scene = "scenes/_menu_test_dummy.scene";
    {
        std::ofstream out("scenes/_menu_test_dummy.scene");
        out << "[scene format=1]\n[node name=\"Dummy\" type=\"Level\"]\n";
    }
    const char* test_menu = "scenes/_menu_test.scene";
    {
        std::ofstream out(test_menu);
        out << "[scene format=1]\n"
            << "[node name=\"Menu\" type=\"LabMenu\"]\n"
            << "[node name=\"First\" type=\"MenuEntry\" parent=\".\"]\n"
            << "title = \"FIRST\"\n"
            << "scene = \"res://scenes/_menu_test_dummy.scene\"\n";
    }

    // 1. Launched from menu: confirm launches dummy, "back" returns to menu, second "back" quits.
    {
        SceneTree tree;
        tree.registry = &reg;
        tree.res_root = ".";
        add_back_navigator(tree.get_root(), true);
        SceneError err;
        CHECK(tree.change_scene_now(test_menu, &err));
        CHECK(!tree.get_nodes_in_group("lab_menu").empty());

        tap(tree, "restart");
        tap(tree, "fire");
        tap(tree, "ui_cancel");  // East should neither play nor quit from the root.
        CHECK(!tree.is_quitting() && !tree.get_nodes_in_group("lab_menu").empty());
        tap(tree, "ui_accept");
        CHECK(tree.get_nodes_in_group("lab_menu").empty());
        CHECK(!tree.is_quitting());

        tap(tree, "back");
        CHECK(!tree.get_nodes_in_group("lab_menu").empty());
        CHECK(!tree.is_quitting());

        tap(tree, "back");
        CHECK(tree.is_quitting());
    }

    // 2. Launched directly (--scene dummy): "back" quits right away.
    {
        SceneTree tree;
        tree.registry = &reg;
        tree.res_root = ".";
        add_back_navigator(tree.get_root(), false);
        SceneError err;
        CHECK(tree.change_scene_now(dummy_scene, &err));
        tap(tree, "back");
        CHECK(tree.is_quitting());
    }

    std::remove(dummy_scene);
    std::remove(test_menu);
}

void click_at(SceneTree& tree, Vec2 pos) {
    PointerState& p = tree.input().pointer();
    p.kind = PointerKind::Mouse;
    p.position = pos;
    p.down = true;
    p.pressure = 1.0f;
    tree.advance(tree.get_physics_delta());
    p.down = false;
    p.pressure = 0.0f;
    tree.advance(tree.get_physics_delta());
}

void test_replay_library() {
    const NodeRegistry reg = make_registry();
    SceneTree tree;
    tree.registry = &reg;
    tree.res_root = ".";
    add_back_navigator(tree.get_root(), true);
    auto* session = tree.get_root()->add_child<SessionState>();
    using Screen = SessionState::Screen;
    SceneError error;
    CHECK(tree.change_scene_now("res://scenes/menu.scene", &error));
    click_at(tree, {330, 40});
    CHECK(session->screen == Screen::Open);
    session->screen = Screen::Library;
    tap(tree, "ui_accept");
    CHECK(session->screen == Screen::Library);
    RecordingCanvas empty;
    tree.draw(empty);
    CHECK(empty.back_count() == 1);
    click_at(tree, {600, 30});
    CHECK(session->screen == Screen::Return && !tree.is_quitting());
    session->screen = Screen::Library;
    session->entries.resize(5);
    tap(tree, "move_right");
    tap(tree, "move_down");
    tap(tree, "ui_accept");
    CHECK(session->selected == 4 && session->screen == Screen::Play);
    session->screen = Screen::Library;
    tap(tree, "ui_cancel");
    CHECK(!tree.is_quitting() && session->screen == Screen::Return);
    session->screen = Screen::Live;
    tap(tree, "switch_tyres");
    CHECK(session->screen == Screen::Open);
    session->screen = Screen::Library;
    click_at(tree, {200, 135});
    CHECK(session->screen == Screen::Play && session->selected == 3);

    // Reproduce the signed-in menu with no account or transport.
    session->screen = Screen::Live;
    session->playback = true;
    session->online = SessionState::Available | SessionState::Connected | SessionState::SignedIn;
    tap(tree, "interact");
    CHECK(tree.get_current_scene()->get_name() == "Online");
    tap(tree, "ui_accept");
    CHECK(tree.get_current_scene()->get_name() == "Online");
    RecordingCanvas online;
    tree.draw(online);
    CHECK(online.back_count() == 1);
    click_at(tree, {600, 30});
    CHECK(tree.get_current_scene()->get_name() == "Menu" && !tree.online && !tree.saves);
}

void test_library() {
    const NodeRegistry reg = make_registry();
    SceneTree tree;
    tree.registry = &reg;
    tree.res_root = ".";
    add_back_navigator(tree.get_root(), true);
    SceneError err;
    CHECK(tree.change_scene_now("res://scenes/menu.scene", &err));
    CHECK(tree.get_nodes_in_group("menu_entries").size() == 5);
    CHECK(!tree.get_current_scene()->get_node("Side"));
    CHECK(!tree.get_current_scene()->get_node("Flight"));
    click_at(tree, {300, 270});
    CHECK(tree.get_current_scene()->get_name() == "Afterparty");
    tap(tree, "back");
    CHECK(tree.paused);
    tap(tree, "move_down");
    tap(tree, "move_down");
    tap(tree, "ui_accept");
    CHECK(tree.get_current_scene()->get_name() == "Menu");

    tap(tree, "move_down");
    tap(tree, "move_down");
    tap(tree, "ui_accept");
    CHECK(tree.get_current_scene()->get_name() == "WheelsUp");
    CHECK(tree.get_current_scene()->get_node("Car"));
    tap(tree, "back");

    tap(tree, "interact");
    CHECK(tree.get_current_scene()->get_name() == "Online");
    tap(tree, "back");
    click_at(tree, {448, 40});
    CHECK(tree.get_current_scene()->get_name() == "Online");
    tap(tree, "back");
    click_at(tree, {300, 219});
    CHECK(tree.get_current_scene()->get_name() == "WheelsUp");
    tap(tree, "back");
    CHECK(!tree.is_quitting());
    click_at(tree, {590, 40});
    CHECK(tree.is_quitting());
}

// A web page can't quit and may have no sign-in: the menus offer neither.
void test_menu_without_online_or_quit() {
    const NodeRegistry reg = make_registry();
    SceneTree tree;
    tree.registry = &reg;
    tree.res_root = ".";
    tree.has_online = false;
    tree.can_quit = false;
    add_back_navigator(tree.get_root(), true);
    SceneError err;
    CHECK(tree.change_scene_now("res://scenes/menu.scene", &err));
    RecordingCanvas menu;
    tree.draw(menu);
    CHECK(menu.has_substring("POCKET LAB"));
    CHECK(!menu.has_substring("QUIT") && !menu.has_substring("ONLINE") && !menu.has_substring("SERVERS"));

    // The hidden buttons and their shortcuts do nothing.
    for (const char* action : {"back", "interact", "servers"}) tap(tree, action);
    for (const Vec2 button : {Vec2{590, 40}, Vec2{448, 40}, Vec2{360, 374}}) click_at(tree, button);
    CHECK(!tree.is_quitting());
    CHECK(tree.get_current_scene()->get_name() == "Menu");

    // Pausing a game offers the menu, with no QUIT row after it.
    CHECK(tree.change_scene_now("res://scenes/side.scene", &err));
    tree.advance(tree.get_physics_delta());
    tap(tree, "pause");
    CHECK(tree.paused);
    RecordingCanvas pause;
    tree.draw(pause);
    CHECK(pause.has_substring("MAIN MENU") && !pause.has_substring("QUIT"));
    tap(tree, "move_up");  // wraps to the last row
    tap(tree, "ui_accept");
    CHECK(!tree.is_quitting() && !tree.get_nodes_in_group("lab_menu").empty());
}

void test_input_scene_exit() {
    const NodeRegistry reg = make_registry();

    // 1. Launched from menu: Back action and on-screen MENU button both return to menu.
    {
        SceneTree tree;
        tree.registry = &reg;
        tree.res_root = ".";
        add_back_navigator(tree.get_root(), true);

        SceneError err;
        CHECK(tree.change_scene_now("res://scenes/menu.scene", &err));
        // Wrap from the first game to Input Test.
        tap(tree, "move_up");
        tap(tree, "ui_accept");
        CHECK(tree.get_nodes_in_group("lab_menu").empty());
        CHECK(back_returns_to_menu(&tree));
        CHECK(!tree.is_quitting());

        tap(tree, "back");
        CHECK(!tree.get_nodes_in_group("lab_menu").empty());
        CHECK(!tree.is_quitting());

        // Re-enter Input Test and exit via the on-screen MENU button.
        click_at(tree, {300, 321});
        CHECK(tree.get_nodes_in_group("lab_menu").empty());
        CHECK(back_returns_to_menu(&tree));

        click_at(tree, {650.0f, 46.0f});
        CHECK(!tree.get_nodes_in_group("lab_menu").empty());
        CHECK(!tree.is_quitting());
    }

    // 2. Launched standalone: on-screen QUIT button quits.
    {
        SceneTree tree;
        tree.registry = &reg;
        tree.res_root = ".";
        add_back_navigator(tree.get_root(), false);

        SceneError err;
        CHECK(tree.change_scene_now("res://scenes/input.scene", &err));
        CHECK(!back_returns_to_menu(&tree));
        CHECK(!tree.is_quitting());

        click_at(tree, {650.0f, 46.0f});
        CHECK(tree.is_quitting());
    }
}

void test_side_yard_win_condition() {
    const NodeRegistry reg = make_registry();
    SceneTree tree;
    tree.registry = &reg;
    tree.res_root = ".";

    SceneError err;
    CHECK(tree.change_scene_now("res://scenes/side.scene", &err));
    tree.advance(tree.get_physics_delta());

    const auto players = tree.get_nodes_in_group("players");
    CHECK(players.size() == 1);
    Node2D* player = players.empty() ? nullptr : players.front()->as_node2d();
    Match* match = find_match(&tree);
    Score* score = find_score(&tree);
    Node* current_scene = tree.get_current_scene();
    Node2D* patroller = (current_scene && current_scene->get_node("Patroller"))
                            ? current_scene->get_node("Patroller")->as_node2d()
                            : nullptr;
    CHECK(player != nullptr);
    CHECK(match != nullptr);
    CHECK(score != nullptr);
    CHECK(patroller != nullptr);
    if (!player || !match || !score || !patroller) return;

    // Regular Pickup1 (+10) keeps the match going.
    player->position = {360.0f, 310.0f};
    tree.advance(tree.get_physics_delta());
    tree.advance(tree.get_physics_delta());
    CHECK(score->score == 10);
    CHECK(match->phase == Match::Phase::Playing);

    // LeafPile behind the fence (+50) wins the yard and freezes the patroller.
    player->position = {1320.0f, 380.0f};
    tree.advance(tree.get_physics_delta());
    tree.advance(tree.get_physics_delta());
    CHECK(score->score == 60);
    CHECK(match->phase == Match::Phase::Won);
    CHECK(match->banner() == "YARD CLEAR");

    const Vec2 frozen_pos = patroller->position;
    for (int i = 0; i < 30; ++i) {
        tree.advance(tree.get_physics_delta());
    }
    CHECK(patroller->position.x == frozen_pos.x);
    CHECK(patroller->position.y == frozen_pos.y);
}

void test_side_yard_pause_menu() {
    const NodeRegistry reg = make_registry();

    // 1. Use Side Yard as a pause fixture with a return path to the main menu.
    {
        SceneTree tree;
        tree.registry = &reg;
        tree.res_root = ".";
        add_back_navigator(tree.get_root(), true);

        SceneError err;
        CHECK(tree.change_scene_now("res://scenes/side.scene", &err));
        CHECK(tree.get_nodes_in_group("lab_menu").empty());
        CHECK(!tree.get_nodes_in_group("pause_menu").empty());

        // Let the runner settle onto the ground first.
        for (int i = 0; i < 30; ++i) {
            tree.advance(tree.get_physics_delta());
        }
        auto find_player = [&]() -> CharacterBody2D* {
            const auto players = tree.get_nodes_in_group("players");
            return players.empty() ? nullptr : static_cast<CharacterBody2D*>(players.front());
        };
        CharacterBody2D* player = find_player();
        Node* scene = tree.get_current_scene();
        Node2D* patroller = (scene && scene->get_node("Patroller"))
                                ? scene->get_node("Patroller")->as_node2d()
                                : nullptr;
        CHECK(player != nullptr && patroller != nullptr);
        if (!player || !patroller) return;
        CHECK(player->velocity.y == 0.0f);

        // Open pause with "pause" and confirm simulation stays frozen across ticks.
        tap(tree, "pause");
        CHECK(tree.paused);
        CHECK(!tree.is_quitting());
        CHECK(tree.get_nodes_in_group("lab_menu").empty());
        const Vec2 paused_player_pos = player->position;
        const Vec2 paused_patroller_pos = patroller->position;
        for (int i = 0; i < 20; ++i) {
            tree.advance(tree.get_physics_delta());
        }
        CHECK(player->position.x == paused_player_pos.x && player->position.y == paused_player_pos.y);
        CHECK(patroller->position.x == paused_patroller_pos.x &&
              patroller->position.y == paused_patroller_pos.y);

        // Pressing "back" while paused resumes instead of leaving for the menu.
        tap(tree, "back");
        CHECK(!tree.paused);
        CHECK(tree.get_nodes_in_group("lab_menu").empty());

        // Opening pause via "back", then confirming RESUME with fire + jump held
        // must not trigger a jump on the resume tick.
        tap(tree, "back");
        CHECK(tree.paused);
        tree.input().press("ui_accept");
        tree.input().press("fire");
        tree.input().press("jump");
        tree.advance(tree.get_physics_delta());
        CHECK(!tree.paused);
        CHECK(player->velocity.y == 0.0f);
        CHECK(player->position.y == paused_player_pos.y);
        tree.input().release("ui_accept");
        tree.input().release("fire");
        tree.input().release("jump");
        tree.advance(tree.get_physics_delta());

        // East also fires in gameplay. While paused it cancels, even over Quit.
        tap(tree, "pause");
        tap(tree, "move_up");
        tree.input().press("fire");
        tap(tree, "ui_cancel");
        tree.input().release("fire");
        CHECK(!tree.paused && !tree.is_quitting());

        // Collect Pickup1 (+10), then choose RESTART (row 1).
        player->position = {360.0f, 310.0f};
        tree.advance(tree.get_physics_delta());
        tree.advance(tree.get_physics_delta());
        CHECK(find_score(&tree) && find_score(&tree)->score == 10);

        tap(tree, "pause");
        CHECK(tree.paused);
        tap(tree, "move_down");
        tap(tree, "ui_accept");
        CHECK(!tree.paused);
        CHECK(find_score(&tree) && find_score(&tree)->score == 0);

        // Choose MAIN MENU (row 2) to return to menu.scene.
        tap(tree, "pause");
        CHECK(tree.paused);
        tap(tree, "move_down");
        tap(tree, "move_down");
        tap(tree, "ui_accept");
        CHECK(!tree.paused);
        CHECK(!tree.get_nodes_in_group("lab_menu").empty());
        CHECK(!tree.is_quitting());
    }

    // 2. Launched standalone: 3 options (click row 2 QUIT quits); after winning, "back" quits directly.
    {
        SceneTree tree;
        tree.registry = &reg;
        tree.res_root = ".";
        add_back_navigator(tree.get_root(), false);

        SceneError err;
        CHECK(tree.change_scene_now("res://scenes/side.scene", &err));
        tree.advance(tree.get_physics_delta());
        tap(tree, "pause");
        CHECK(tree.paused);
        click_at(tree, {360.0f, 296.0f});
        CHECK(!tree.paused);
        CHECK(tree.is_quitting());
    }
    {
        SceneTree tree;
        tree.registry = &reg;
        tree.res_root = ".";
        add_back_navigator(tree.get_root(), false);

        SceneError err;
        CHECK(tree.change_scene_now("res://scenes/side.scene", &err));
        tree.advance(tree.get_physics_delta());
        const auto players = tree.get_nodes_in_group("players");
        CHECK(!players.empty());
        if (!players.empty()) {
            players.front()->as_node2d()->position = {1320.0f, 380.0f};
            tree.advance(tree.get_physics_delta());
            tree.advance(tree.get_physics_delta());
        }
        CHECK(find_match(&tree) && find_match(&tree)->phase == Match::Phase::Won);
        tap(tree, "back");
        CHECK(!tree.paused);
        CHECK(tree.is_quitting());
    }
}

void test_menu_servers_button_requires_sign_in() {
    const NodeRegistry reg = make_registry();
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "pocket_menu_servers_test";
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir, ec);
    const std::string cred_path = (dir / "online-credential").string();

    // 1. Signed out: SERVERS button renders greyed out, and shortcut/click stays on Menu.
    Color disabled_color{};
    {
        OnlineAccount account(nullptr, cred_path);
        account.load();
        SceneTree tree;
        tree.registry = &reg;
        tree.res_root = ".";
        tree.online = &account;
        add_back_navigator(tree.get_root(), true);
        SceneError err;
        CHECK(tree.change_scene_now("res://scenes/menu.scene", &err));
        RecordingCanvas c;
        tree.draw(c);
        const Color* servers_color = c.find_color(" SERVERS");
        CHECK(servers_color != nullptr);
        if (servers_color) disabled_color = *servers_color;
        tap(tree, "servers");
        CHECK(tree.get_current_scene()->get_name() == "Menu");
        click_at(tree, {350.0f, 370.0f});
        CHECK(tree.get_current_scene()->get_name() == "Menu");
    }

    // 2. Signed in: SERVERS button renders active, and shortcut/click opens Servers.
    {
        CHECK(write_credential(cred_path, Credential{"https://service.test", "p_abc", "Pilot 4821", "p_abc.r.sec.tag"}));
        OnlineAccount account(nullptr, cred_path);
        account.load();
        FixedLocalIpProvider ip("192.168.1.10");
        SceneTree tree;
        tree.registry = &reg;
        tree.res_root = ".";
        tree.online = &account;
        tree.server_session = tree.get_root()->add_child<ServerSession>(account, &ip);
        add_back_navigator(tree.get_root(), true);
        SceneError err;
        CHECK(tree.change_scene_now("res://scenes/menu.scene", &err));
        RecordingCanvas c;
        tree.draw(c);
        const Color* servers_color = c.find_color(" SERVERS");
        CHECK(servers_color != nullptr && servers_color->g > disabled_color.g);

        tap(tree, "servers");
        CHECK(tree.get_current_scene()->get_name() == "Servers");
        tap(tree, "back");
        CHECK(tree.get_current_scene()->get_name() == "Menu");

        click_at(tree, {350.0f, 370.0f});
        CHECK(tree.get_current_scene()->get_name() == "Servers");
    }

    std::filesystem::remove_all(dir, ec);
}

void test_local_service_badge() {
    const NodeRegistry reg = make_registry();
    const std::filesystem::path dir = std::filesystem::path("build/test-tmp/menu-local-gs-test");
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir, ec);
    const std::string cred_path = (dir / "online-credential").string();

    // 1. Default / real service URL: no local indicator drawn.
    {
        SceneTree tree;
        tree.registry = &reg;
        tree.res_root = ".";
        SceneError err;
        CHECK(tree.change_scene_now("res://scenes/menu.scene", &err));
        RecordingCanvas c1;
        tree.draw(c1);
        CHECK(!c1.has_prefix("LOCAL GS"));

        tree.service_url_override = "https://api.example.net";
        RecordingCanvas c2;
        tree.draw(c2);
        CHECK(!c2.has_prefix("LOCAL GS"));
    }

    // 2. Signed out with local --service-url override: shows LOCAL GS badge.
    {
        SceneTree tree;
        tree.registry = &reg;
        tree.res_root = ".";
        tree.service_url_override = "http://127.0.0.1:8080";
        SceneError err;
        CHECK(tree.change_scene_now("res://scenes/menu.scene", &err));
        RecordingCanvas c;
        tree.draw(c);
        CHECK(c.has_prefix("LOCAL GS  127.0.0.1:8080"));
    }

    // 3. Signed in against a local service (even without CLI override): shows LOCAL GS badge.
    {
        CHECK(write_credential(cred_path, Credential{"http://localhost:18082", "p_loc", "Pilot 1", "p_loc.r.s.t"}));
        OnlineAccount account(nullptr, cred_path);
        account.load();
        SceneTree tree;
        tree.registry = &reg;
        tree.res_root = ".";
        tree.online = &account;
        SceneError err;
        CHECK(tree.change_scene_now("res://scenes/menu.scene", &err));
        RecordingCanvas c;
        tree.draw(c);
        CHECK(c.has_prefix("LOCAL GS  LOCALHOST:18082"));
    }

    std::filesystem::remove_all(dir, ec);
}

void test_servers_and_room_navigation() {
    struct NullHttpTransport final : HttpTransport {
        HttpResponse send(const HttpRequest&) override { return {503, "", ""}; }
    };

    const NodeRegistry reg = make_registry();
    const std::filesystem::path dir = std::filesystem::path("build/test-tmp/menu-room-flow-test");
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir, ec);
    const std::string cred_path = (dir / "online-credential").string();
    CHECK(write_credential(cred_path, Credential{"https://service.test", "p_abc", "Pilot 4821", "p_abc.r.sec.tag"}));

    NullHttpTransport net;
    OnlineAccount account(&net, cred_path);
    account.load();
    FixedLocalIpProvider ip("192.168.1.10");

    SceneTree tree;
    tree.registry = &reg;
    tree.res_root = ".";
    tree.online = &account;
    ServerSession* session = tree.get_root()->add_child<ServerSession>(account, &ip);
    tree.server_session = session;
    add_back_navigator(tree.get_root(), true);
    SceneError err;
    CHECK(tree.change_scene_now("res://scenes/menu.scene", &err));

    tap(tree, "interact");
    tap(tree, "move_down");
    tap(tree, "ui_accept");
    RecordingCanvas confirmation;
    tree.draw(confirmation);
    CHECK(confirmation.has_substring("PRESS AGAIN TO SIGN OUT"));
    tree.input().press("fire");
    tap(tree, "ui_cancel");
    tree.input().release("fire");
    CHECK(account.is_signed_in() && tree.get_current_scene()->get_name() == "Menu");

    // Menu -> Servers -> HOST ROOM -> Room.
    tap(tree, "servers");
    CHECK(tree.get_current_scene()->get_name() == "Servers");
    RecordingCanvas browser;
    tree.draw(browser);
    CHECK(browser.back_count() == 1);
    click_at(tree, {600, 30});
    CHECK(tree.get_current_scene()->get_name() == "Menu");
    tap(tree, "servers");
    tap(tree, "ui_accept");
    CHECK(session->is_in_room());
    CHECK(tree.get_current_scene()->get_name() == "Room");

    RecordingCanvas c_room;
    tree.draw(c_room);
    CHECK(c_room.has_prefix("MEMBERS (1/4)"));
    CHECK(c_room.find_color("PILOT 4821") != nullptr);
    CHECK(c_room.back_count() == 1);
    CHECK(!c_room.has_substring("BACK TO MENU"));

    // Cancel with CLOSE ROOM selected keeps hosting, even when East also fires.
    tap(tree, "move_up");
    tree.input().press("fire");
    tap(tree, "ui_cancel");
    tree.input().release("fire");
    CHECK(session->is_in_room());
    CHECK(tree.get_current_scene()->get_name() == "Menu");

    // Re-enter Room, then click top-right BACK button -> returns to Menu keeping room active.
    tap(tree, "servers");
    CHECK(tree.get_current_scene()->get_name() == "Room");
    click_at(tree, {600.0f, 32.0f});
    CHECK(session->is_in_room());
    CHECK(tree.get_current_scene()->get_name() == "Menu");

    // Back to Menu shortcut also keeps room active and shows ROOM 1/4 button.
    tap(tree, "servers");
    CHECK(tree.get_current_scene()->get_name() == "Room");
    tap(tree, "back");
    CHECK(tree.get_current_scene()->get_name() == "Menu");
    RecordingCanvas c_menu;
    tree.draw(c_menu);
    CHECK(c_menu.find_color(" ROOM 1/4") != nullptr);

    // Pressing "servers" on Menu jumps straight back into Room.
    tap(tree, "servers");
    CHECK(tree.get_current_scene()->get_name() == "Room");

    // Select CLOSE ROOM (row 2) -> stops hosting and returns to Servers.
    tap(tree, "move_down");
    tap(tree, "move_down");
    tap(tree, "ui_accept");
    CHECK(!session->is_in_room());
    CHECK(tree.get_current_scene()->get_name() == "Servers");

    account.wait();
    std::filesystem::remove_all(dir, ec);
}

void test_server_scrolling() {
    struct Listings : HttpTransport {
        int count = 6;
        HttpResponse send(const HttpRequest& req) override {
            if (req.method != "GET") return {200, R"({"access_token":"tok","expires_in":900})", ""};
            std::string result = R"({"service":"pocketlab.1","servers":[)";
            for (int i = 0; i < count; ++i) {
                if (i) result += ",";
                const std::string id = std::to_string(i + 1);
                result += R"({"server_id":"s_)" + id + R"(","display_name":"Room )" + id +
                          R"(","address":"192.0.2.1","port":6869,"reach":"lan","players":1,"max_players":4})";
            }
            return {200, result + "]}", ""};
        }
    } net;
    const std::string path = "build/test-tmp/menu-scroll-credential";
    CHECK(write_credential(path, {"https://service.test", "p_test", "Pilot", "p_test.r.sec.tag"}));
    OnlineAccount account(&net, path);
    account.load();
    FixedLocalIpProvider ip("192.0.2.2");
    const NodeRegistry reg = make_registry();
    SceneTree tree;
    tree.registry = &reg;
    tree.res_root = ".";
    tree.online = &account;
    auto* session = tree.get_root()->add_child<ServerSession>(account, &ip);
    tree.server_session = session;
    add_back_navigator(tree.get_root(), true);
    SceneError err;
    CHECK(tree.change_scene_now("res://scenes/servers.scene", &err));
    auto refresh = [&] {
        session->refresh_servers();
        tree.advance(tree.get_physics_delta());
        account.wait();
        tree.advance(tree.get_physics_delta());
        tree.step_physics();
        CHECK(session->get_listings().size() == static_cast<size_t>(net.count));
    };
    auto shows = [&](const char* text) {
        RecordingCanvas canvas;
        tree.draw(canvas);
        return canvas.has_substring(text);
    };
    refresh();
    CHECK(shows("HOST ROOM") && !shows("ROOM 3"));
    tree.input().add_scroll(0.5f);
    tree.step_physics();
    tree.input().add_scroll(0.5f);
    tree.step_physics();
    tree.step_physics();
    CHECK(!shows("HOST ROOM") && shows("REFRESH SERVERS") && shows("ROOM 3"));
    tree.input().add_scroll(99);
    tree.step_physics();
    CHECK(shows("ROOM 6") && shows("ITEM 5 / 10"));
    net.count = 1;
    refresh();
    CHECK(shows("HOST ROOM") && shows("ROOM 1") && !shows("ROOM 2"));
    net.count = 6;
    refresh();

    auto contact = [&](float x, float y, bool down) {
        auto& p = tree.input().pointer();
        p.kind = PointerKind::Touch;
        p.position = {x, y};
        p.down = down;
        tree.step_physics();
    };
    contact(180, 150, true);  // Start on Host.
    contact(180, 18, true);
    contact(180, 18, false);
    CHECK(!session->is_in_room() && shows("ROOM 5"));
    contact(180, 370, true);  // Return to the same row after dragging.
    contact(180, 300, true);
    contact(180, 370, false);
    CHECK(!session->is_in_room());
    contact(680, 395, true);
    contact(680, 395, false);
    CHECK(shows("ROOM 6"));
    contact(180, 370, true);
    tree.input().pointer().cancelled = true;
    contact(180, 370, false);
    CHECK(!session->is_in_room());
    tree.input().pointer().cancelled = false;
    click_at(tree, {180, 370});
    CHECK(session->is_in_room() && session->get_room_name() == "Room 6");
    account.wait();
    std::remove(path.c_str());
}

void test_room_host_pulls_client_into_game() {
    struct StubRoomHttp final : HttpTransport {
        HttpResponse send(const HttpRequest& req) override {
            if (req.url.find("/servers") == std::string::npos) {
                return {200, R"({"access_token":"tok","expires_in":900})", ""};
            }
            if (req.method == "GET") {
                return {200,
                        R"({"service":"pocketlab.1","servers":[{"server_id":"s_1","display_name":"Host Pilot Room","address":"192.168.1.10","port":6869,"reach":"lan","players":1,"max_players":4}]})",
                        ""};
            }
            if (req.method == "POST") {
                return {200,
                        R"({"server_id":"s_1","service":"pocketlab.1","reach":"lan","lan_address":"192.168.1.10","port":6869,"expires_at":"2026-12-16T18:00:00Z","refresh_after":60})",
                        ""};
            }
            if (req.method == "DELETE") return {204, "", ""};
            return {503, "", ""};
        }
    };

    class VirtualConnectionFactory final : public ConnectionFactory {
    public:
        std::unique_ptr<ConnectionListener> listen(uint16_t port) override {
            auto& slot = state_->listeners[port];
            if (slot.open) return std::make_unique<Listener>(state_, port, false);
            slot.open = true;
            slot.pending.clear();
            return std::make_unique<Listener>(state_, port, true);
        }

        std::unique_ptr<Connection> connect(std::string_view, uint16_t port) override {
            auto it = state_->listeners.find(port);
            if (it == state_->listeners.end() || !it->second.open) {
                auto dead = create_virtual_connection_pair();
                dead.a->close();
                return std::move(dead.b);
            }
            ConnectionPair pair = create_virtual_connection_pair();
            it->second.pending.push_back(std::move(pair.a));
            return std::move(pair.b);
        }

    private:
        struct State {
            struct Slot {
                bool open = false;
                std::deque<std::unique_ptr<Connection>> pending;
            };
            std::map<uint16_t, Slot> listeners;
        };

        class Listener final : public ConnectionListener {
        public:
            Listener(std::shared_ptr<State> state, uint16_t port, bool open)
                : state_(std::move(state)), port_(port), open_(open) {}
            ~Listener() override { close(); }
            bool is_open() const override { return open_; }
            uint16_t get_port() const override { return port_; }
            std::unique_ptr<Connection> accept() override {
                if (!open_ || !state_) return nullptr;
                auto it = state_->listeners.find(port_);
                if (it == state_->listeners.end() || it->second.pending.empty()) return nullptr;
                auto conn = std::move(it->second.pending.front());
                it->second.pending.pop_front();
                return conn;
            }
            void close() override {
                if (open_ && state_) state_->listeners[port_].open = false;
                open_ = false;
            }

        private:
            std::shared_ptr<State> state_;
            uint16_t port_ = 0;
            bool open_ = false;
        };

        std::shared_ptr<State> state_ = std::make_shared<State>();
    };

    const NodeRegistry reg = make_registry();
    const std::filesystem::path dir = std::filesystem::path("build/test-tmp/menu-room-pull-test");
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir, ec);
    const std::string host_cred = (dir / "host-cred").string();
    const std::string client_cred = (dir / "client-cred").string();
    CHECK(write_credential(host_cred, Credential{"https://service.test", "p_host", "Host Pilot", "p_host.r.sec.tag"}));
    CHECK(write_credential(client_cred, Credential{"https://service.test", "p_c1", "Wing One", "p_c1.r.sec.tag"}));

    StubRoomHttp host_net, client_net;
    OnlineAccount host_acc(&host_net, host_cred);
    OnlineAccount client_acc(&client_net, client_cred);
    host_acc.load();
    client_acc.load();
    FixedLocalIpProvider ip("192.168.1.10");
    VirtualConnectionFactory conn_factory;

    SceneTree host_tree;
    host_tree.registry = &reg;
    host_tree.res_root = ".";
    host_tree.online = &host_acc;
    ServerSession* host_session = host_tree.get_root()->add_child<ServerSession>(host_acc, &ip, &conn_factory);
    host_tree.server_session = host_session;
    add_back_navigator(host_tree.get_root(), true);

    SceneTree client_tree;
    client_tree.registry = &reg;
    client_tree.res_root = ".";
    client_tree.online = &client_acc;
    ServerSession* client_session = client_tree.get_root()->add_child<ServerSession>(client_acc, &ip, &conn_factory);
    client_tree.server_session = client_session;
    add_back_navigator(client_tree.get_root(), true);

    SceneError err;
    CHECK(host_tree.change_scene_now("res://scenes/menu.scene", &err));
    CHECK(client_tree.change_scene_now("res://scenes/servers.scene", &err));

    // Host starts a 4-player room.
    host_session->start_hosting(4);
    host_tree.advance(host_tree.get_physics_delta());
    host_acc.wait();
    host_tree.advance(host_tree.get_physics_delta());
    CHECK(host_session->is_in_room());

    // Client searches and joins -> switches to Room with 2 members.
    client_session->refresh_servers();
    client_tree.advance(client_tree.get_physics_delta());
    client_acc.wait();
    client_tree.advance(client_tree.get_physics_delta());
    for (int i = 0; i < 4; ++i) tap(client_tree, "move_down");
    tap(client_tree, "ui_accept");
    CHECK(client_tree.get_current_scene_path() == "res://scenes/room.scene");

    for (int i = 0; i < 4; ++i) {
        host_tree.advance(host_tree.get_physics_delta());
        client_tree.advance(client_tree.get_physics_delta());
    }
    CHECK(host_session->get_members().size() == 2);
    CHECK(client_session->is_room_connected() && client_session->get_members().size() == 2);

    // Load the pause fixture directly; it isn't listed in the game picker.
    CHECK(host_tree.change_scene_now("res://scenes/side.scene", &err));
    CHECK(host_tree.get_current_scene_path() == "res://scenes/side.scene");
    host_tree.advance(host_tree.get_physics_delta());
    client_tree.advance(client_tree.get_physics_delta());
    CHECK(client_tree.get_current_scene_path() == "res://scenes/side.scene");

    // Client backs out locally via PauseMenu -> MAIN MENU; remains connected and isn't yanked back.
    tap(client_tree, "back");
    CHECK(client_tree.paused);
    tap(client_tree, "move_down");
    tap(client_tree, "move_down");
    tap(client_tree, "ui_accept");
    CHECK(client_tree.get_current_scene_path() == "res://scenes/menu.scene");
    CHECK(client_session->is_in_room());
    for (int i = 0; i < 4; ++i) {
        host_tree.advance(host_tree.get_physics_delta());
        client_tree.advance(client_tree.get_physics_delta());
    }
    CHECK(client_tree.get_current_scene_path() == "res://scenes/menu.scene");

    // Client opens Room, sees IN GAME + JOIN MATCH, and can rejoin via row 0.
    tap(client_tree, "servers");
    CHECK(client_tree.get_current_scene_path() == "res://scenes/room.scene");
    RecordingCanvas c_room;
    client_tree.draw(c_room);
    CHECK(c_room.has_substring("IN GAME"));
    CHECK(c_room.has_substring("JOIN MATCH"));

    tap(client_tree, "ui_accept");
    CHECK(client_tree.get_current_scene_path() == "res://scenes/side.scene");
    host_tree.advance(host_tree.get_physics_delta());
    const auto join_reqs = host_session->take_join_match_requests();
    CHECK(join_reqs.size() == 1 && join_reqs[0] == "p_c1");

    // Client backs out again to Room before Host returns to Menu.
    tap(client_tree, "back");
    tap(client_tree, "move_down");
    tap(client_tree, "move_down");
    tap(client_tree, "ui_accept");
    CHECK(client_tree.get_current_scene_path() == "res://scenes/menu.scene");
    tap(client_tree, "servers");
    CHECK(client_tree.get_current_scene_path() == "res://scenes/room.scene");

    // Host returns to Menu -> active_room_scene clears; Client already on Room stays there.
    tap(host_tree, "back");
    tap(host_tree, "move_down");
    tap(host_tree, "move_down");
    tap(host_tree, "ui_accept");
    CHECK(host_tree.get_current_scene_path() == "res://scenes/menu.scene");
    host_tree.advance(host_tree.get_physics_delta());
    client_tree.advance(client_tree.get_physics_delta());
    CHECK(host_session->get_active_room_scene().empty());
    CHECK(client_session->get_active_room_scene().empty());
    CHECK(client_tree.get_current_scene_path() == "res://scenes/room.scene");

    // Host launches Input Test -> Client pulled in -> Host returns to Menu -> Client returns to Room.
    tap(host_tree, "move_up");
    tap(host_tree, "ui_accept");
    CHECK(host_tree.get_current_scene_path() == "res://scenes/input.scene");
    host_tree.advance(host_tree.get_physics_delta());
    client_tree.advance(client_tree.get_physics_delta());
    CHECK(client_tree.get_current_scene_path() == "res://scenes/input.scene");

    tap(host_tree, "back");
    CHECK(host_tree.get_current_scene_path() == "res://scenes/menu.scene");
    host_tree.advance(host_tree.get_physics_delta());
    client_tree.advance(client_tree.get_physics_delta());
    CHECK(client_tree.get_current_scene_path() == "res://scenes/room.scene");

    host_session->shutdown();
    client_session->shutdown();
    host_acc.wait();
    client_acc.wait();
    std::filesystem::remove_all(dir, ec);
}

}  // namespace

// Keeps the bytes of everything drawn, to compare two runs exactly.
struct ByteCanvas : Canvas {
    StateBuffer drawn;
    void backend_fill_rect(Vec2 position, Vec2 size, Color color) override { put('r', position, size, color); }
    void backend_line(Vec2 from, Vec2 to, Color color) override { put('l', from, to, color); }
    void backend_fill_convex(const Vec2* points, int count, Color color) override {
        for (int i = 0; i < count; ++i) drawn.put(points[i]);
        put('c', color);
    }
    void backend_text(Vec2 position, std::string_view text, Color color, int scale) override {
        for (char c : text) drawn.put(c);
        put('t', position, color, scale);
    }
    int backend_texture(std::string_view path, Vec2* size) override {
        *size = {512, 512};
        return static_cast<int>(path.size());
    }
    void backend_draw_texture(int texture, Vec2 source, Vec2 source_size, const Vec2 corners[4],
                              Color modulate) override {
        for (int i = 0; i < 4; ++i) drawn.put(corners[i]);
        put('s', texture, source, source_size, modulate);
    }
    template <class... T>
    void put(const T&... values) { (drawn.put(values), ...); }
};

// Plays recorded frames: how long each took and which actions were held.
struct RecordedFrames : Platform {
    struct Frame {
        double elapsed;
        std::vector<const char*> held;
    };
    std::vector<Frame> frames;
    size_t next = 0;
    std::vector<std::string> music;  // started, in order
    std::vector<size_t> shown;       // what each frame drew, and its tick

    bool begin_frame(Input& input, double& elapsed) override {
        if (next == frames.size()) return false;
        if (next > 0) for (const char* action : frames[next - 1].held) input.release(action);
        for (const char* action : frames[next].held) input.press(action);
        elapsed = frames[next++].elapsed;
        return true;
    }
    void end_frame(SceneTree& tree) override {
        for (const MusicCommand& cmd : tree.audio().take_pending_music())
            if (cmd.kind == MusicCommand::Kind::Play) music.push_back(cmd.path);
        tree.audio().take_pending();
        ByteCanvas canvas;
        tree.draw(canvas);
        canvas.put(tree.get_physics_tick(), tree.get_physics_remainder());
        shown.push_back(std::hash<std::string_view>{}(canvas.drawn.as_string_view()));
    }
};

// A recording made while files were downloading must play back the same when
// they are all there, and the other way round.
void test_downloads_do_not_change_a_recording() {
    const NodeRegistry reg = make_registry();
    struct Run {
        std::vector<size_t> shown;
        std::vector<std::string> music;
        int waits = 0;
    };
    enum class Music { Ready, Late, Failed };

    for (const int entry : {2, 3}) {  // Wheels Up and Afterparty
        const std::string game = entry == 2 ? "/wheels_up.scene" : "/afterparty.scene";
        std::vector<RecordedFrames::Frame> frames(2, {1.0 / 60, {}});
        for (int i = 0; i < entry; ++i) {
            frames.push_back({1.0 / 60, {"move_down"}});
            frames.push_back({1.0 / 60, {}});
        }
        frames.push_back({1.0 / 60, {"ui_accept"}});
        frames.push_back({0.25, {}});  // how the platform reports the wait
        for (int i = 0; i < 900; ++i) {
            // Uneven frames, so some run no tick and some run two.
            RecordedFrames::Frame frame{0.007 + 0.004 * (i % 6), {}};
            if (i % 45 == 5) frame.held.push_back("ui_accept");
            if (i % 60 == 20) frame.held.push_back("interact");
            if (i % 200 > 60) frame.held.push_back("move_up");
            if (i % 90 > 60) frame.held.push_back("move_left");
            frames.push_back(frame);
        }

        const auto play = [&](int wait, Music music) {
            Run run;
            RecordedFrames platform;
            platform.frames = frames;
            SceneTree tree;
            tree.registry = &reg;
            tree.res_root = ".";
            tree.is_scene_ready = [&](std::string_view path) {
                if (!path.ends_with(game) || run.waits == wait) return true;
                ++run.waits;
                return false;
            };
            tree.audio().file_state = [&](std::string_view path) {
                if (music == Music::Ready || path.find("/music/") == std::string_view::npos) return SoundFile::Ready;
                if (music == Music::Failed) return SoundFile::Failed;
                return platform.next < 400 ? SoundFile::Loading : SoundFile::Ready;
            };
            SceneError error;
            CHECK(tree.change_scene_now("res://scenes/menu.scene", &error));
            while (run_frame(platform, tree)) {}
            CHECK(tree.get_current_scene_path().ends_with(game));
            run.shown = platform.shown;
            run.music = platform.music;
            return run;
        };

        const Run all_there = play(0, Music::Ready);
        const Run late = play(500, Music::Late);
        const Run no_music = play(37, Music::Failed);
        CHECK(all_there.waits == 0 && late.waits == 500 && no_music.waits == 37);
        CHECK(all_there.shown.size() == frames.size());
        CHECK(std::set(all_there.shown.begin(), all_there.shown.end()).size() > frames.size() / 2);  // it moves
        // While it waits, the last frame shown is the menu's, not the game's.
        const size_t picked = 2 * static_cast<size_t>(entry) + 2;
        for (const Run* run : {&late, &no_music}) {
            CHECK(run->shown.size() == frames.size());
            for (size_t i = 0; i < run->shown.size(); ++i) {
                if ((run->shown[i] == all_there.shown[i]) != (i != picked)) {
                    std::printf("%s: frame %zu\n", game.c_str(), i);
                    CHECK(false);
                    break;
                }
            }
        }
        CHECK(!all_there.music.empty() && no_music.music.empty());
        CHECK(entry == 2 || !late.music.empty());  // Wheels Up's first tune plays once, so it is skipped
    }
}

int main() {
    test_downloads_do_not_change_a_recording();
    test_replay_library();
    test_library();
    test_menu_launch_and_back_navigation();
    test_menu_without_online_or_quit();
    test_input_scene_exit();
    test_side_yard_win_condition();
    test_side_yard_pause_menu();
    test_menu_servers_button_requires_sign_in();
    test_local_service_badge();
    test_servers_and_room_navigation();
    test_server_scrolling();
    test_room_host_pulls_client_into_game();
    if (g_failures > 0) {
        std::printf("%d failures\n", g_failures);
        return 1;
    }
    std::printf("all menu tests passed\n");
    return 0;
}

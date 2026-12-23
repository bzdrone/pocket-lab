#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "engine/camera_2d.h"
#include "engine/canvas.h"
#include "engine/input_prompts.h"
#include "engine/online/online_account.h"
#include "engine/online/server_session.h"
#include "engine/scene_file.h"
#include "engine/scene_tree.h"
#include "engine/value.h"
#include "game/common.h"
#include "game/scenes.h"
#include "game/session.h"

namespace pocket {

namespace {

constexpr real_t kCardX = 56.0f;
constexpr real_t kCardW = 608.0f;

struct MenuBox {
    Vec2 pos, size;
    bool contains(Vec2 p) const {
        return p.x >= pos.x && p.x < pos.x + size.x && p.y >= pos.y && p.y < pos.y + size.y;
    }
};

constexpr MenuBox kReplays{{276, 20}, {106, 44}};
constexpr MenuBox kOnline{{392, 20}, {132, 44}};
constexpr MenuBox kBack{{536, 8}, {128, 40}};
constexpr MenuBox kQuit{{536, 20}, {128, 44}};
constexpr MenuBox kPrevious{{56, 352}, {128, 44}};
constexpr MenuBox kServers{{284, 352}, {152, 44}};
constexpr MenuBox kNext{{536, 352}, {128, 44}};

struct CardList {
    int rows;
    real_t top, step, height;

    int pages(int count) const { return (count + rows - 1) / rows; }
    MenuBox card(int row) const { return {{kCardX, top + row * step}, {kCardW, height}}; }
};

constexpr CardList kGames{5, 94, 51, 46};
constexpr CardList kRecordings{3, 100, 82, 72};

constexpr Color kBg{18, 23, 32, 255};
constexpr Color kAccent{120, 235, 255, 255};
constexpr Color kGood{140, 230, 140, 255};
constexpr Color kQuitAccent{255, 110, 96, 255};
constexpr Color kSand{241, 236, 223, 255};
constexpr Color kMuted{150, 168, 188, 255};
constexpr Color kCardFill{22, 29, 41, 255};
constexpr Color kCardSelectedFill{30, 41, 59, 255};
constexpr Color kCardBorder{56, 70, 92, 255};
constexpr Color kDisabledFill{18, 22, 31, 255};
constexpr Color kDisabledBorder{38, 46, 60, 255};
constexpr Color kDisabledText{78, 90, 108, 255};

constexpr real_t kPausePanelW = 360.0f;
constexpr real_t kPauseRowH = 44.0f;
constexpr real_t kPauseRowGap = 8.0f;
constexpr real_t kPauseRowPadX = 24.0f;
constexpr real_t kPauseHeaderH = 68.0f;
constexpr real_t kPauseFooterH = 40.0f;
constexpr Color kPauseScrim{8, 11, 18, 175};

void draw_button(Canvas& canvas, InputDevice device, MenuBox box, std::string_view action,
                 std::string_view label, Color color, bool enabled = true) {
    const bool touch = device == InputDevice::Touch || device == InputDevice::Pen;
    canvas.fill_rect(box.pos, box.size, enabled ? kCardFill : kDisabledFill);
    canvas.stroke_rect(box.pos, box.size, enabled ? kCardBorder : kDisabledBorder);
    auto glyph = action.empty() || touch ? PromptGlyph{} : prompt_for_action(action, device);
    if (glyph.kind == PromptGlyphKind::Text) glyph.kind = PromptGlyphKind::Badge;
    const int scale = glyph.kind == PromptGlyphKind::FaceDiamond ? 2 : 1;
    const real_t key = measure_prompt_glyph(glyph, scale);
    const real_t width = key + 8 * static_cast<real_t>(label.size());
    const Vec2 origin = box.pos + Vec2{(box.size.x - width) / 2, box.size.y / 2 - 4};
    const Color glyph_color = enabled ? kSand : kDisabledText;
    draw_prompt_glyph(canvas, origin - Vec2{0, scale == 2 ? 4.0f : 0.0f}, glyph, scale,
                      glyph_color, glyph_color);
    canvas.draw_text(origin + Vec2{key, 0}, label, enabled ? color : kDisabledText, 1);
}

void draw_page_buttons(Canvas& canvas, InputDevice device) {
    const bool touch = device == InputDevice::Touch || device == InputDevice::Pen;
    draw_button(canvas, device, kPrevious, "move_left", touch ? "< PREV" : " PREV", kSand);
    draw_button(canvas, device, kNext, "move_right", touch ? "NEXT >" : " NEXT", kSand);
}

// One selectable row in scenes/menu.scene.
// Properties: title, subtitle, scene.
class MenuEntry : public Node {
public:
    MenuEntry() : Node("MenuEntry") { add_to_group("menu_entries"); }

    std::string title;
    std::string subtitle;
    std::string scene;

protected:
    bool _set(std::string_view key, const Value& value) override {
        if (key == "title") return value.get(&title);
        if (key == "subtitle") return value.get(&subtitle);
        if (key == "scene") return value.get(&scene);
        return Node::_set(key, value);
    }
};

// Built-in 720x480 game and test-scene picker for Pocket Lab.
class LabMenu : public Node {
public:
    LabMenu() : Node("LabMenu") { add_to_group("lab_menu"); }

protected:
    bool _set(std::string_view key, const Value& value) override {
        if (key == "online_scene") return value.get(&online_scene_);
        if (key == "servers_scene") return value.get(&servers_scene_);
        if (key == "room_scene") return value.get(&room_scene_);
        return Node::_set(key, value);
    }

    void _ready() override {
        pointer_was_down_ = get_tree()->input().pointer().down;
    }

    void _physics_process(double) override {
        SceneTree* tree = get_tree();
        const Input& input = tree->input();
        const auto& pointer = input.pointer();
        const bool tapped = pointer.down && !pointer_was_down_;
        pointer_was_down_ = pointer.down;

        if (auto* session = session_state(tree)) {
            using Screen = SessionState::Screen;
            if (session->screen == Screen::Library) {
                browse(*session, input, tapped);
                return;
            }
            if (session->screen != Screen::Live) return;
            if (input.is_action_just_pressed("switch_tyres") || (tapped && kReplays.contains(pointer.position))) {
                session->screen = Screen::Open;
                return;
            }
        }

        // BackNavigator handles the back shortcut. Neither action takes list focus.
        if (input.is_action_just_pressed("back")) return;
        if (tree->can_quit && tapped && kQuit.contains(pointer.position)) {
            tree->quit();
            return;
        }
        if (online_available(tree) && (input.is_action_just_pressed("interact") ||
                                       (tapped && kOnline.contains(pointer.position)))) {
            tree->change_scene_to_file(online_scene_);
            return;
        }
        if (in_active_room(tree) && (input.is_action_just_pressed("servers") ||
                                      (tapped && kServers.contains(pointer.position)))) {
            tree->change_scene_to_file(room_scene_);
            return;
        }
        if (servers_available(tree) && (input.is_action_just_pressed("servers") ||
                                        (tapped && kServers.contains(pointer.position)))) {
            tree->change_scene_to_file(servers_scene_);
            return;
        }

        const auto entries = collect_entries(tree);
        const int count = static_cast<int>(entries.size());
        if (!count) return;
        selected_ %= count;
        const int pages = kGames.pages(count);
        const bool prev = input.is_action_just_pressed("move_left") || (tapped && kPrevious.contains(pointer.position));
        const bool next = input.is_action_just_pressed("move_right") || (tapped && kNext.contains(pointer.position));
        if (pages > 1 && (prev || next)) {
            const int page = (selected_ / kGames.rows + (next ? 1 : -1) + pages) % pages;
            selected_ = std::min(page * kGames.rows + selected_ % kGames.rows, count - 1);
            return;
        }
        if (input.is_action_just_pressed("move_up")) selected_ = (selected_ + count - 1) % count;
        if (input.is_action_just_pressed("move_down")) selected_ = (selected_ + 1) % count;
        if (tapped) {
            const int first = selected_ / kGames.rows * kGames.rows;
            for (int row = 0; row < kGames.rows && first + row < count; ++row) {
                if (kGames.card(row).contains(pointer.position)) {
                    tree->change_scene_to_file(entries[first + row]->scene);
                    return;
                }
            }
        }
        if (input.is_action_just_pressed("ui_accept"))
            tree->change_scene_to_file(entries[selected_]->scene);
    }

    void _draw(Canvas& canvas) override {
        SceneTree* tree = get_tree();
        const Vec2 screen = tree->viewport_size;
        const InputDevice device = tree->input().active_device();
        const bool touch = device == InputDevice::Touch || device == InputDevice::Pen;
        const auto entries = collect_entries(tree);
        const int count = static_cast<int>(entries.size());
        const int page = selected_ / kGames.rows;
        const int pages = kGames.pages(count);

        canvas.fill_rect({0, 0}, screen, kBg);
        canvas.fill_rect({0, 0}, {screen.x, 4}, kAccent);
        auto* session = session_state(tree);
        const bool library = session && session->screen == SessionState::Screen::Library;
        canvas.draw_text({kCardX, 24}, library ? "REPLAYS" : "POCKET LAB", kSand, session ? 2 : 3);
        if (library) {
            draw_menu_back(canvas, tree->input());
            if (session->entries.size() > kRecordings.rows) draw_page_buttons(canvas, device);
            draw_library(canvas, *session, device);
            return;
        }
        if (session) draw_button(canvas, device, kReplays, "switch_tyres", " REPLAYS", kAccent);
        if (online_available(tree)) draw_button(canvas, device, kOnline, "interact", " ONLINE", kAccent);
        if (tree->can_quit) draw_button(canvas, device, kQuit, "back", " QUIT", kQuitAccent);
        canvas.draw_text({kCardX, 76}, "LIBRARY", kMuted, 1);

        for (int row = 0; row < kGames.rows; ++row) {
            const int i = page * kGames.rows + row;
            if (i >= count) break;
            const MenuEntry& entry = *entries[i];
            const bool selected = i == selected_;
            const auto box = kGames.card(row);
            canvas.fill_rect(box.pos, box.size, selected ? kCardSelectedFill : kCardFill);
            canvas.stroke_rect(box.pos, box.size, selected ? kAccent : kCardBorder);
            if (selected) canvas.fill_rect(box.pos, {5, box.size.y}, kAccent);
            if (selected) canvas.draw_text(box.pos + Vec2{20, 15}, ">", kAccent, 2);
            canvas.draw_text(box.pos + Vec2{52, 6}, entry.title, selected ? kSand : kMuted, 2);
            canvas.draw_text(box.pos + Vec2{52, 28}, entry.subtitle, selected ? kAccent : kMuted, 1);
        }

        const bool active_room = in_active_room(tree);
        const bool show_servers = (tree->has_online && tree->has_servers && !servers_scene_.empty()) || active_room;
        if (active_room) {
            const ServerSession* room = tree->server_session;
            const auto& members = room->get_members();
            const int max_p = room->get_room_max_players();
            std::string label = " ROOM ";
            if (room->get_mode() == ServerSession::Mode::Hosting || !members.empty()) {
                label += std::to_string(members.size());
            } else {
                label += "...";
            }
            if (max_p > 0) label += "/" + std::to_string(max_p);
            draw_button(canvas, device, kServers, "servers", label, kAccent, true);
        } else if (show_servers) {
            draw_button(canvas, device, kServers, "servers", " SERVERS", kGood, servers_available(tree));
        }
        if (pages > 1) {
            draw_page_buttons(canvas, device);
            const std::string label = "PAGE " + std::to_string(page + 1) + " / " + std::to_string(pages);
            const real_t page_y = show_servers ? 404.0f : 368.0f;
            canvas.draw_text({screen.x / 2 - 4 * static_cast<real_t>(label.size()), page_y}, label, kAccent, 1);
        }
        const real_t hint_y = show_servers ? 432.0f : 420.0f;
        if (touch) {
            canvas.draw_text({kCardX, hint_y}, "TAP A TITLE TO PLAY", kMuted, 1);
        } else {
            const auto hint = pages > 1 ? "UP/DOWN MOVE    LEFT/RIGHT PAGE    " : "UP/DOWN MOVE    ";
            draw_prompt_line_centered(canvas, screen.x, hint_y, hint, prompt_for_action("ui_accept", device),
                                      " PLAY", 1, kMuted, kSand);
        }
        draw_local_service_badge(canvas, tree);
    }

private:
    static void browse(SessionState& session, const Input& input, bool tapped) {
        using Screen = SessionState::Screen;
        const auto pos = input.pointer().position;
        if (menu_back_requested(input, tapped)) {
            session.screen = Screen::Return;
            return;
        }
        const int count = static_cast<int>(session.entries.size());
        if (!count) return;
        int& i = session.selected;
        if (input.is_action_just_pressed("move_up")) i = (i + count - 1) % count;
        if (input.is_action_just_pressed("move_down")) i = (i + 1) % count;
        const int pages = kRecordings.pages(count);
        const bool prev = input.is_action_just_pressed("move_left") || (tapped && kPrevious.contains(pos));
        const bool next = input.is_action_just_pressed("move_right") || (tapped && kNext.contains(pos));
        if (pages > 1 && (prev || next)) {
            i = ((i / kRecordings.rows + (next ? 1 : -1) + pages) % pages) * kRecordings.rows;
            return;
        }
        if (tapped) {
            const int first = i / kRecordings.rows * kRecordings.rows;
            for (int row = 0; row < kRecordings.rows && first + row < count; ++row) {
                if (kRecordings.card(row).contains(pos)) {
                    i = first + row;
                    session.screen = Screen::Play;
                    return;
                }
            }
        }
        if (input.is_action_just_pressed("ui_accept"))
            session.screen = Screen::Play;
    }

    static void draw_library(Canvas& canvas, const SessionState& session, InputDevice device) {
        const int count = static_cast<int>(session.entries.size());
        const int page = session.selected / kRecordings.rows;
        canvas.draw_text({kCardX, 76}, "RECENT SESSIONS   /   NEWEST FIRST", kMuted);
        if (!count) canvas.draw_text({kCardX, 150}, "NO RECORDINGS YET", kSand, 2);
        for (int row = 0; row < kRecordings.rows; ++row) {
            const int i = page * kRecordings.rows + row;
            if (i >= count) break;
            const MenuBox box = kRecordings.card(row);
            const bool selected = session.selected == i;
            canvas.fill_rect(box.pos, box.size, selected ? kCardSelectedFill : kCardFill);
            canvas.stroke_rect(box.pos, box.size, selected ? kAccent : kCardBorder);
            const auto& label = session.entries[i];
            canvas.draw_text(box.pos + Vec2{18, 12}, (selected ? "> " : "  ") + label.title,
                             selected ? kSand : kMuted, 2);
            canvas.draw_text(box.pos + Vec2{50, 44}, label.detail, selected ? kAccent : kMuted);
        }
        if (count) canvas.draw_text({310, 368}, "PAGE " + std::to_string(page + 1) + " / " +
                                    std::to_string(kRecordings.pages(count)), kAccent);
        if (!session.message.empty()) canvas.draw_text({kCardX, 420}, session.message, kQuitAccent);
        else if (count && (device == InputDevice::Touch || device == InputDevice::Pen))
            canvas.draw_text({kCardX, 420}, "TAP A SESSION TO PLAY", kMuted);
        else if (count) draw_prompt_line_centered(canvas, 720, 420, "UP/DOWN MOVE    ",
            prompt_for_action("ui_accept", device), " PLAY SESSION", 1, kMuted, kSand);
    }

    static std::vector<MenuEntry*> collect_entries(const SceneTree* tree) {
        std::vector<MenuEntry*> out;
        if (!tree) return out;
        for (Node* node : tree->get_nodes_in_group("menu_entries")) {
            out.push_back(static_cast<MenuEntry*>(node));
        }
        return out;
    }

    bool in_active_room(const SceneTree* tree) const {
        return tree && tree->server_session && tree->server_session->is_in_room() && !room_scene_.empty();
    }

    bool online_available(const SceneTree* tree) const { return tree->has_online && !online_scene_.empty(); }

    bool servers_available(const SceneTree* tree) const {
        if (!tree || !tree->has_online || !tree->has_servers || servers_scene_.empty()) return false;
        if (tree->online) return tree->online->is_signed_in();
        if (const auto* session = session_state(const_cast<SceneTree*>(tree))) {
            return session->playback && (session->online & SessionState::SignedIn) != 0;
        }
        return false;
    }

    std::string online_scene_;
    std::string servers_scene_;
    std::string room_scene_;
    int selected_ = 0;
    bool pointer_was_down_ = true;
};

// Root-level handler for the "back" action (Esc / Select / Guide): returns to
// the menu from a launched game when started from menu.scene, and quits otherwise.
class BackNavigator : public Node {
public:
    explicit BackNavigator(bool return_to_menu)
        : Node("BackNavigator"), return_to_menu_(return_to_menu) {
        process_mode = ProcessMode::Always;
        add_to_group("back_navigator");
    }

    bool return_to_menu() const { return return_to_menu_; }

protected:
    void _physics_process(double delta) override {
        (void)delta;
        SceneTree* tree = get_tree();
        if (!tree || !tree->input().is_action_just_pressed("back")) return;
        if (auto* s = session_state(tree); s && s->screen != SessionState::Screen::Live) return;
        // Submenus handle cancel and pointer presses together before any row action.
        if (tree->get_current_scene() && tree->get_current_scene()->is_in_group("submenu")) return;
        // PauseMenu owns "back" during play and while paused; once the match
        // has ended (or in scenes without a PauseMenu), "back" exits directly.
        if (!tree->get_nodes_in_group("pause_menu").empty() &&
            (tree->paused || match_playing(tree))) {
            return;
        }
        trigger_back(tree);
    }

private:
    bool return_to_menu_ = false;
};

// Opt-in scene overlay that pauses SceneTree simulation and offers
// Resume / Restart / Main Menu (when launched from menu) / Quit.
// Properties: start_paused (default false).
class PauseMenu : public Node {
public:
    PauseMenu() : Node("PauseMenu") {
        process_mode = ProcessMode::Always;
        add_to_group("pause_menu");
        CanvasLayer* overlay_layer = add_child<CanvasLayer>();
        overlay_layer->layer = 100;
        overlay_layer->add_child<Overlay>(this);
    }

protected:
    bool _set(std::string_view key, const Value& value) override {
        if (key == "start_paused") return value.get(&start_paused_);
        return Node::_set(key, value);
    }

    void _ready() override {
        if (SceneTree* tree = get_tree()) {
            pointer_was_down_ = tree->input().pointer().down;
            if (start_paused_) {
                tree->paused = true;
                selected_ = 0;
            }
        }
    }

    void _exit_tree() override {
        if (SceneTree* tree = get_tree(); tree && tree->paused) {
            tree->paused = false;
        }
    }

    void _physics_process(double delta) override {
        (void)delta;
        SceneTree* tree = get_tree();
        if (!tree) return;

        const Input& input = tree->input();
        const bool pointer_down = input.pointer().down;
        const bool pointer_tapped = pointer_down && !pointer_was_down_;
        pointer_was_down_ = pointer_down;

        const bool toggle =
            input.is_action_just_pressed("pause") || input.is_action_just_pressed("back");

        if (!tree->paused) {
            if (toggle && match_playing(tree)) {
                tree->paused = true;
                selected_ = 0;
            }
            return;
        }

        if (toggle || input.is_action_just_pressed("ui_cancel")) {
            tree->paused = false;
            return;
        }

        const std::vector<Item> items = build_items(tree);
        const int count = static_cast<int>(items.size());
        selected_ = ((selected_ % count) + count) % count;

        if (input.is_action_just_pressed("move_up")) {
            selected_ = (selected_ + count - 1) % count;
        }
        if (input.is_action_just_pressed("move_down")) {
            selected_ = (selected_ + 1) % count;
        }

        if (pointer_tapped) {
            const Layout layout = compute_layout(tree->viewport_size, count);
            const Vec2 pos = input.pointer().position;
            if (pos.x >= layout.row_x && pos.x <= layout.row_x + layout.row_w) {
                for (int i = 0; i < count; ++i) {
                    const real_t ry = layout.row_y(i);
                    if (pos.y >= ry && pos.y <= ry + kPauseRowH) {
                        selected_ = i;
                        activate(tree, items[static_cast<size_t>(i)].action);
                        return;
                    }
                }
            }
        }

        if (input.is_action_just_pressed("ui_accept")) {
            activate(tree, items[static_cast<size_t>(selected_)].action);
        }
    }

private:
    enum class Action : uint8_t { Resume, Restart, MainMenu, Quit };

    struct Item {
        Action action;
        const char* label;
        bool is_quit;
    };

    struct Layout {
        real_t panel_x;
        real_t panel_y;
        real_t panel_h;
        real_t row_x;
        real_t row_w;
        real_t row_y(int index) const {
            return panel_y + kPauseHeaderH + static_cast<real_t>(index) * (kPauseRowH + kPauseRowGap);
        }
    };

    class Overlay : public Node {
    public:
        explicit Overlay(PauseMenu* owner) : Node("Overlay"), owner_(owner) {}

    protected:
        void _draw(Canvas& canvas) override { owner_->draw_overlay(canvas); }

    private:
        PauseMenu* owner_;
    };

    static std::vector<Item> build_items(const SceneTree* tree) {
        std::vector<Item> items;
        items.push_back({Action::Resume, "RESUME", false});
        items.push_back({Action::Restart, "RESTART", false});
        if (back_returns_to_menu(tree)) {
            items.push_back({Action::MainMenu, "MAIN MENU", false});
        }
        if (tree->can_quit) items.push_back({Action::Quit, "QUIT", true});
        return items;
    }

    static Layout compute_layout(Vec2 viewport, int count) {
        const real_t rows_h = static_cast<real_t>(count) * kPauseRowH +
                              static_cast<real_t>(std::max(0, count - 1)) * kPauseRowGap;
        const real_t panel_h = kPauseHeaderH + rows_h + kPauseFooterH;
        const real_t panel_x = (viewport.x - kPausePanelW) * 0.5f;
        const real_t panel_y = (viewport.y - 20.0f - panel_h) * 0.5f;
        return {panel_x, panel_y, panel_h, panel_x + kPauseRowPadX, kPausePanelW - 2.0f * kPauseRowPadX};
    }

    static void activate(SceneTree* tree, Action action) {
        if (!tree) return;
        tree->paused = false;
        switch (action) {
            case Action::Resume:
                break;
            case Action::Restart:
                tree->reload_current_scene();
                break;
            case Action::MainMenu:
                trigger_back(tree);
                break;
            case Action::Quit:
                tree->quit();
                break;
        }
    }

    void draw_overlay(Canvas& canvas) const {
        const SceneTree* tree = get_tree();
        if (!tree || !tree->paused) return;

        const Vec2 screen = tree->viewport_size;
        const InputDevice device = tree->input().active_device();
        const std::vector<Item> items = build_items(tree);
        const int count = static_cast<int>(items.size());
        const Layout layout = compute_layout(screen, count);

        canvas.fill_rect({0, 0}, screen, kPauseScrim);
        canvas.fill_rect({layout.panel_x, layout.panel_y}, {kPausePanelW, layout.panel_h}, kBg);
        canvas.stroke_rect({layout.panel_x, layout.panel_y}, {kPausePanelW, layout.panel_h},
                           kCardBorder);
        canvas.fill_rect({layout.panel_x, layout.panel_y}, {kPausePanelW, 4}, kAccent);

        const std::string_view heading = "PAUSED";
        const real_t heading_w = 32.0f * static_cast<real_t>(heading.size());
        canvas.draw_text({layout.panel_x + (kPausePanelW - heading_w) * 0.5f, layout.panel_y + 18.0f},
                         heading, kSand, 4);

        for (int i = 0; i < count; ++i) {
            const Item& item = items[static_cast<size_t>(i)];
            const bool selected = i == selected_;
            const real_t ry = layout.row_y(i);
            const Color accent = item.is_quit ? kQuitAccent : kAccent;
            canvas.fill_rect({layout.row_x, ry}, {layout.row_w, kPauseRowH},
                             selected ? kCardSelectedFill : kCardFill);
            canvas.stroke_rect({layout.row_x, ry}, {layout.row_w, kPauseRowH},
                               selected ? accent : kCardBorder);
            if (selected) {
                canvas.fill_rect({layout.row_x, ry}, {5, kPauseRowH}, accent);
            }
            const std::string row_text =
                std::string(selected ? "> " : "  ") + item.label;
            const Color title_col =
                selected ? (item.is_quit ? kQuitAccent : kSand) : Color{190, 204, 220, 255};
            canvas.draw_text({layout.row_x + 14.0f, ry + 14.0f}, row_text, title_col, 2);
        }

        const real_t fy = layout.panel_y + layout.panel_h - 24.0f;
        if (device == InputDevice::Touch || device == InputDevice::Pen) {
            const std::string_view msg = "TAP AN OPTION";
            const real_t msg_w = 8.0f * static_cast<real_t>(msg.size());
            canvas.draw_text({layout.panel_x + (kPausePanelW - msg_w) * 0.5f, fy}, msg, kMuted, 1);
            return;
        }

        const PromptGlyph confirm = prompt_for_action("ui_accept", device);
        const PromptGlyph resume = prompt_for_action("ui_cancel", device);
        const real_t select_w = measure_prompt_line("", confirm, " SELECT   ", 1);
        const real_t total_w = select_w + measure_prompt_line("", resume, " RESUME", 1);
        const real_t fx = layout.panel_x + (kPausePanelW - total_w) * 0.5f;
        draw_prompt_line(canvas, {fx, fy}, "", confirm, " SELECT   ", 1, kMuted, kSand);
        draw_prompt_line(canvas, {fx + select_w, fy}, "", resume, " RESUME", 1, kMuted, kSand);
    }

    int selected_ = 0;
    bool start_paused_ = false;
    bool pointer_was_down_ = true;
};

}  // namespace

void draw_menu_back(Canvas& canvas, const Input& input) {
    draw_button(canvas, input.active_device(), kBack, "ui_cancel", " BACK", kSand);
}

bool menu_back_requested(const Input& input, bool tapped) {
    return input.is_action_just_pressed("ui_cancel") || input.is_action_just_pressed("back") ||
           (tapped && kBack.contains(input.pointer().position));
}

void register_menu_types(NodeRegistry& registry) {
    registry.add<LabMenu>("LabMenu");
    registry.add<MenuEntry>("MenuEntry");
}

void register_pause_menu_type(NodeRegistry& registry) {
    registry.add<PauseMenu>("PauseMenu");
}

void add_back_navigator(Node* root, bool return_to_menu) {
    if (root) root->add_child<BackNavigator>(return_to_menu);
}

bool back_returns_to_menu(const SceneTree* tree) {
    if (!tree || !tree->get_nodes_in_group("lab_menu").empty()) return false;
    for (const Node* node : tree->get_nodes_in_group("back_navigator")) {
        if (static_cast<const BackNavigator*>(node)->return_to_menu()) return true;
    }
    return false;
}

void trigger_back(SceneTree* tree) {
    if (!tree) return;
    if (back_returns_to_menu(tree)) {
        tree->debug_collisions = false;
        tree->change_scene_to_file("res://scenes/menu.scene");
    } else if (tree->can_quit) {
        tree->quit();
    }
}

}  // namespace pocket

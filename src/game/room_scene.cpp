// The Room screen (scenes/room.scene): live room roster, endpoint status,
// and host/member controls backed by ServerSession and Connection.

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

#include "engine/canvas.h"
#include "engine/input_prompts.h"
#include "engine/online/server_session.h"
#include "engine/scene_file.h"
#include "engine/scene_tree.h"
#include "engine/value.h"
#include "game/common.h"
#include "game/scenes.h"

namespace pocket {
namespace {

constexpr real_t kLeft = 56.0f;
constexpr real_t kWidth = 608.0f;
constexpr real_t kActionY0 = 262.0f;
constexpr real_t kRowH = 34.0f;
constexpr real_t kRowGap = 6.0f;
constexpr int kMaxVisibleMembers = 4;

struct RoomBox {
    Vec2 pos, size;
    bool contains(Vec2 p) const {
        return p.x >= pos.x && p.x < pos.x + size.x && p.y >= pos.y && p.y < pos.y + size.y;
    }
};

constexpr RoomBox kBackButton{{536.0f, 14.0f}, {128.0f, 36.0f}};

constexpr Color kBg{18, 23, 32, 255};
constexpr Color kAccent{120, 235, 255, 255};
constexpr Color kWarn{255, 110, 96, 255};
constexpr Color kGood{140, 230, 140, 255};
constexpr Color kSand{241, 236, 223, 255};
constexpr Color kMuted{150, 168, 188, 255};
constexpr Color kPanel{22, 29, 41, 255};
constexpr Color kPanelSelected{30, 41, 59, 255};
constexpr Color kBorder{56, 70, 92, 255};

std::string upper(std::string text) {
    for (char& c : text) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return text;
}

std::string truncate_text(const std::string& text, size_t max_len) {
    if (text.size() <= max_len) return text;
    if (max_len <= 3) return text.substr(0, max_len);
    return text.substr(0, max_len - 3) + "...";
}

std::string format_region(const std::string& region, const char* empty_label) {
    return region.empty() ? std::string(empty_label) : upper(region);
}

std::string format_players(int players, int max_players) {
    if (max_players > 0) return std::to_string(players) + "/" + std::to_string(max_players);
    return std::to_string(players);
}

class RoomScreen : public Node {
public:
    RoomScreen() : Node("RoomScreen") {}

    std::string servers_scene;

protected:
    bool _set(std::string_view key, const Value& value) override {
        if (key == "servers_scene") return value.get(&servers_scene);
        return Node::_set(key, value);
    }

    void _ready() override {
        SceneTree* tree = get_tree();
        if (!tree) return;
        pointer_was_down_ = tree->input().pointer().down;
        was_in_room_ = tree->server_session && tree->server_session->is_in_room();
    }

    void _physics_process(double delta) override {
        (void)delta;
        SceneTree* tree = get_tree();
        if (!tree) return;
        ServerSession* session = tree->server_session;
        if (session && session->is_in_room()) {
            was_in_room_ = true;
        } else if (was_in_room_ && !servers_scene.empty()) {
            tree->change_scene_to_file(servers_scene);
            return;
        }

        const View view = current_view(session);
        const int count = row_count(view, session);
        selected_ = ((selected_ % count) + count) % count;

        const Input& input = tree->input();
        if (input.is_action_just_pressed("move_up")) selected_ = (selected_ + count - 1) % count;
        if (input.is_action_just_pressed("move_down")) selected_ = (selected_ + 1) % count;
        if (input.is_action_just_pressed("move_left")) adjust_row(view, session, selected_, -1);
        if (input.is_action_just_pressed("move_right")) adjust_row(view, session, selected_, 1);

        const bool pointer_down = input.pointer().down;
        const bool tapped = pointer_down && !pointer_was_down_;
        pointer_was_down_ = pointer_down;
        if (tapped) {
            const Vec2 pos = input.pointer().position;
            if (kBackButton.contains(pos)) {
                trigger_back(tree);
                return;
            }
            const real_t y0 = row_y0(view);
            for (int idx = 0; idx < count; ++idx) {
                const real_t y = y0 + static_cast<real_t>(idx) * (kRowH + kRowGap);
                if (pos.x >= kLeft && pos.x <= kLeft + kWidth && pos.y >= y && pos.y <= y + kRowH) {
                    selected_ = idx;
                    activate_row(tree, view, session, idx);
                    return;
                }
            }
        }
        if (input.is_action_just_pressed("fire") || input.is_action_just_pressed("restart")) {
            activate_row(tree, view, session, selected_);
        }
    }

    void _draw(Canvas& canvas) override {
        SceneTree* tree = get_tree();
        if (!tree) return;
        const ServerSession* session = tree->server_session;
        const View view = current_view(session);
        const Vec2 screen = tree->viewport_size;

        canvas.fill_rect({0, 0}, screen, kBg);
        canvas.fill_rect({0, 0}, {screen.x, 4}, kAccent);
        canvas.draw_text({kLeft, 14}, "ROOM", kSand, 4);

        const InputDevice device = tree->input().active_device();
        const bool touch = device == InputDevice::Touch || device == InputDevice::Pen;
        canvas.fill_rect(kBackButton.pos, kBackButton.size, kPanel);
        canvas.stroke_rect(kBackButton.pos, kBackButton.size, kBorder);
        auto back_glyph = touch ? PromptGlyph{} : prompt_for_action("back", device);
        if (back_glyph.kind == PromptGlyphKind::Text) back_glyph.kind = PromptGlyphKind::Badge;
        const int glyph_scale = back_glyph.kind == PromptGlyphKind::FaceDiamond ? 2 : 1;
        const real_t key_w = measure_prompt_glyph(back_glyph, glyph_scale);
        const std::string_view back_label = touch ? "BACK" : " BACK";
        const real_t label_w = key_w + 8.0f * static_cast<real_t>(back_label.size());
        const Vec2 back_origin = kBackButton.pos + Vec2{(kBackButton.size.x - label_w) * 0.5f, 14.0f};
        draw_prompt_glyph(canvas, back_origin - Vec2{0.0f, glyph_scale == 2 ? 4.0f : 0.0f},
                          back_glyph, glyph_scale, kSand, kSand);
        canvas.draw_text(back_origin + Vec2{key_w, 0.0f}, back_label, kSand, 1);

        if (view == View::Unavailable) {
            draw_unavailable(canvas, session);
        } else {
            draw_header(canvas, view, session);
            draw_members(canvas, view, session);
            draw_actions(canvas, view, session);
        }

        if (!touch) {
            const PromptGlyph select_glyph = prompt_for_action("fire", device);
            const PromptGlyph hint_back_glyph = prompt_for_action("back", device);
            const real_t part1 = measure_prompt_line("UP/DOWN MOVE    ", select_glyph, " SELECT    ", 1);
            const real_t part2 = measure_prompt_line("", hint_back_glyph, " BACK", 1);
            const real_t fx = (screen.x - (part1 + part2)) * 0.5f;
            draw_prompt_line(canvas, {fx, 432.0f}, "UP/DOWN MOVE    ", select_glyph, " SELECT    ", 1,
                             kMuted, kSand);
            draw_prompt_line(canvas, {fx + part1, 432.0f}, "", hint_back_glyph, " BACK", 1,
                             kMuted, kSand);
        }
        draw_local_service_badge(canvas, tree);
    }

private:
    enum class View { Unavailable, Hosting, Joined };

    View current_view(const ServerSession* session) const {
        if (!session) return View::Unavailable;
        switch (session->get_mode()) {
            case ServerSession::Mode::Hosting: return View::Hosting;
            case ServerSession::Mode::Joined: return View::Joined;
            case ServerSession::Mode::Idle: return View::Unavailable;
        }
        return View::Unavailable;
    }

    bool can_join_match(View view, const ServerSession* session) const {
        return view == View::Joined && session && session->is_room_connected() &&
               !session->get_active_room_scene().empty();
    }

    int row_count(View view, const ServerSession* session) const {
        switch (view) {
            case View::Unavailable: return 1;
            case View::Hosting: return 4;
            case View::Joined: return can_join_match(view, session) ? 3 : 2;
        }
        return 1;
    }

    real_t row_y0(View view) const {
        return view == View::Unavailable ? 186.0f : kActionY0;
    }

    void adjust_row(View view, ServerSession* session, int idx, int delta) {
        if (!session || view != View::Hosting) return;
        if (idx == 1) session->cycle_hosted_region(delta);
    }

    void return_to_servers(SceneTree* tree) {
        if (!servers_scene.empty()) tree->change_scene_to_file(servers_scene);
        else trigger_back(tree);
    }

    void activate_row(SceneTree* tree, View view, ServerSession* session, int idx) {
        if (view == View::Unavailable) {
            trigger_back(tree);
            return;
        }
        if (!session) return;
        if (view == View::Hosting) {
            switch (idx) {
                case 0:
                    session->toggle_hosted_wan_port();
                    break;
                case 1:
                    session->cycle_hosted_region(1);
                    break;
                case 2:
                    session->stop_hosting();
                    return_to_servers(tree);
                    break;
                case 3:
                    trigger_back(tree);
                    break;
            }
            return;
        }
        if (view == View::Joined) {
            if (can_join_match(view, session)) {
                switch (idx) {
                    case 0:
                        session->request_join_match();
                        break;
                    case 1:
                        session->leave_server();
                        return_to_servers(tree);
                        break;
                    case 2:
                        trigger_back(tree);
                        break;
                }
            } else if (idx == 0) {
                session->leave_server();
                return_to_servers(tree);
            } else {
                trigger_back(tree);
            }
        }
    }

    void draw_row_box(Canvas& canvas, real_t y, bool selected, Color accent) const {
        canvas.fill_rect({kLeft, y}, {kWidth, kRowH}, selected ? kPanelSelected : kPanel);
        canvas.stroke_rect({kLeft, y}, {kWidth, kRowH}, selected ? accent : kBorder);
        if (selected) canvas.fill_rect({kLeft, y}, {5, kRowH}, accent);
    }

    void draw_unavailable(Canvas& canvas, const ServerSession* session) const {
        canvas.fill_rect({kLeft, 72}, {kWidth, 98}, kPanel);
        canvas.stroke_rect({kLeft, 72}, {kWidth, 98}, kBorder);
        canvas.draw_text({kLeft + 16, 86}, "NOT IN A ROOM", kWarn, 2);
        const char* reason = session ? "HOST OR JOIN A ROOM FROM SERVERS." : "THIS RUN HAS NO ROOM SESSION.";
        canvas.draw_text({kLeft + 16, 120}, reason, kMuted, 1);

        draw_row_box(canvas, 186.0f, true, kAccent);
        canvas.draw_text({kLeft + 14, 198.0f}, "> BACK", kSand, 2);
    }

    void draw_header(Canvas& canvas, View view, const ServerSession* session) const {
        canvas.fill_rect({kLeft, 58}, {kWidth, 72}, kPanel);
        canvas.stroke_rect({kLeft, 58}, {kWidth, 72}, kBorder);

        const auto& members = session->get_members();
        const int max_p = session->get_room_max_players();
        std::string room_name = session->get_room_name();
        if (room_name.empty()) room_name = "POCKET LAB ROOM";

        std::string heading = "CONNECTING TO ROOM...";
        Color heading_col = kAccent;
        std::string detail;
        if (view == View::Hosting) {
            const auto& cfg = session->get_host_config();
            const auto& reg = session->get_registration();
            const bool active = session->is_registered();
            if (!active) {
                heading = "HOSTING (REGISTERING...)";
            } else if (reg.reach == "lan+wan") {
                heading = "HOSTING (LAN+WAN)";
                heading_col = kGood;
            } else if (reg.reach == "wan") {
                heading = "HOSTING (WAN)";
                heading_col = kGood;
            } else {
                heading = "HOSTING (LAN)";
                heading_col = kGood;
            }
            const std::string lan_str =
                active ? (reg.lan_address.empty() ? std::string("NONE")
                                                  : reg.lan_address + ":" + std::to_string(reg.port))
                       : (cfg.address + ":" + std::to_string(cfg.port));
            const std::string wan_str =
                (active && reg.wan_port > 0) ? (reg.wan_address + ":" + std::to_string(reg.wan_port))
                                             : "OFF";
            detail = "LAN: " + lan_str + "   WAN: " + wan_str;
        } else {
            const auto& s = session->get_joined();
            if (session->is_room_connected()) {
                heading = "CONNECTED";
                heading_col = kGood;
            }
            detail = "ENDPOINT: " + s.address + ":" + std::to_string(s.port) + " (" + upper(s.reach) + ")";
        }

        canvas.draw_text({kLeft + 16, 66}, heading, heading_col, 2);

        const int count = static_cast<int>(members.size());
        std::string line2 =
            "ROOM: " + upper(room_name) + "   PLAYERS: " + format_players(count, max_p);
        if (!session->get_active_room_scene().empty()) {
            line2 += "   IN GAME";
        }
        canvas.draw_text({kLeft + 16, 92}, truncate_text(line2, 70), kSand, 1);

        if (!session->get_status_message().empty()) {
            detail += "   " + upper(session->get_status_message());
        }
        canvas.draw_text({kLeft + 16, 110}, truncate_text(detail, 70), kMuted, 1);
    }

    void draw_members(Canvas& canvas, View view, const ServerSession* session) const {
        canvas.fill_rect({kLeft, 138}, {kWidth, 114}, kPanel);
        canvas.stroke_rect({kLeft, 138}, {kWidth, 114}, kBorder);

        const auto& members = session->get_members();
        const int max_p = session->get_room_max_players();
        const std::string hdr =
            "MEMBERS (" + format_players(static_cast<int>(members.size()), max_p) + ")";
        canvas.draw_text({kLeft + 16, 146}, hdr, kMuted, 1);

        if (members.empty()) {
            const char* wait_msg = (view == View::Joined && !session->is_room_connected())
                                       ? "CONNECTING TO ROOM..."
                                       : "NO ROSTER YET.";
            canvas.draw_text({kLeft + 16, 176}, wait_msg, kAccent, 2);
            return;
        }

        const bool overflow = static_cast<int>(members.size()) > kMaxVisibleMembers;
        const int shown = overflow ? (kMaxVisibleMembers - 1) : static_cast<int>(members.size());
        for (int i = 0; i < shown; ++i) {
            const RoomMember& m = members[static_cast<size_t>(i)];
            const real_t y = 166.0f + static_cast<real_t>(i) * 21.0f;
            const std::string name = m.display_name.empty() ? m.player_id : upper(m.display_name);
            canvas.draw_text({kLeft + 16, y}, truncate_text(name, 30), kSand, 2);
            if (m.is_host) {
                canvas.draw_text({kLeft + kWidth - 78.0f, y + 4.0f}, "(HOST)", kGood, 1);
            }
        }
        if (overflow) {
            const int more = static_cast<int>(members.size()) - shown;
            const real_t y = 166.0f + static_cast<real_t>(shown) * 21.0f;
            canvas.draw_text({kLeft + 16, y + 4.0f}, "+ " + std::to_string(more) + " MORE", kMuted, 1);
        }
    }

    void draw_actions(Canvas& canvas, View view, const ServerSession* session) const {
        if (view == View::Hosting) {
            const auto& cfg = session->get_host_config();
            const auto& reg = session->get_registration();
            const bool active = session->is_registered();
            const bool direct_wan = active && reg.reach == "wan" && reg.lan_address.empty();
            std::string wan_label = "WAN PORT: WAIT FOR REGISTRATION";
            if (direct_wan) {
                wan_label = "WAN PORT: DIRECT WAN";
            } else if (active) {
                wan_label = reg.wan_port > 0
                                ? "WAN PORT: ON (PORT " + std::to_string(reg.wan_port) + ")"
                                : "WAN PORT: OFF (LAN ONLY)";
            }
            const std::string labels[4] = {
                wan_label,
                "REGION: " + format_region(cfg.region, "UNDEFINED"),
                "CLOSE ROOM",
                "BACK TO MENU",
            };
            for (int i = 0; i < 4; ++i) {
                const bool selected = i == selected_;
                const real_t y = kActionY0 + static_cast<real_t>(i) * (kRowH + kRowGap);
                draw_row_box(canvas, y, selected, i == 2 ? kWarn : kAccent);
                canvas.draw_text({kLeft + 14, y + 9}, truncate_text((selected ? "> " : "  ") + labels[i], 36),
                                 selected ? kSand : kMuted, 2);
            }
            return;
        }

        if (can_join_match(view, session)) {
            const char* labels[3] = {"JOIN MATCH", "LEAVE ROOM", "BACK TO MENU"};
            for (int i = 0; i < 3; ++i) {
                const bool selected = i == selected_;
                const real_t y = kActionY0 + static_cast<real_t>(i) * (kRowH + kRowGap);
                const Color accent = i == 0 ? kGood : (i == 1 ? kWarn : kAccent);
                draw_row_box(canvas, y, selected, accent);
                canvas.draw_text({kLeft + 14, y + 9}, std::string(selected ? "> " : "  ") + labels[i],
                                 selected ? kSand : kMuted, 2);
            }
            return;
        }

        const char* labels[2] = {"LEAVE ROOM", "BACK TO MENU"};
        for (int i = 0; i < 2; ++i) {
            const bool selected = i == selected_;
            const real_t y = kActionY0 + static_cast<real_t>(i) * (kRowH + kRowGap);
            draw_row_box(canvas, y, selected, i == 0 ? kWarn : kAccent);
            canvas.draw_text({kLeft + 14, y + 9}, std::string(selected ? "> " : "  ") + labels[i],
                             selected ? kSand : kMuted, 2);
        }
    }

    int selected_ = 0;
    bool pointer_was_down_ = false;
    bool was_in_room_ = false;
};

}  // namespace

void register_room_types(NodeRegistry& registry) { registry.add<RoomScreen>("RoomScreen"); }

}  // namespace pocket

// The Servers screen (scenes/servers.scene): browse, join, and start hosting
// rooms against the game services backend (docs/SERVER-BROWSER.md).
// Only reachable when signed in; sends no requests when signed out.

#include <algorithm>
#include <cctype>
#include <cmath>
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
constexpr real_t kBrowseRowY0 = 138.0f;
constexpr real_t kRowH = 38.0f;
constexpr real_t kRowGap = 6.0f;
constexpr int kVisibleBrowseRows = 6;
constexpr real_t kRowStep = kRowH + kRowGap;
constexpr real_t kListHeight = kVisibleBrowseRows * kRowStep - kRowGap;
constexpr real_t kScrollX = kLeft + kWidth + 12;
constexpr real_t kDragThreshold = 8;

real_t thumb_height(int count) {
    return std::max(24.0f, kListHeight * kVisibleBrowseRows / count);
}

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

class ServersScreen : public Node {
public:
    ServersScreen() : Node("ServersScreen") { add_to_group("submenu"); }

    std::string room_scene;
    std::string service = "pocketlab.1";
    int default_port = 6869;
    int default_max_players = 4;

protected:
    bool _set(std::string_view key, const Value& value) override {
        if (key == "room_scene") return value.get(&room_scene);
        if (key == "service") return value.get(&service);
        if (key == "default_port") return value.get(&default_port);
        if (key == "default_max_players") return value.get(&default_max_players);
        return Node::_set(key, value);
    }

    void _ready() override {
        SceneTree* tree = get_tree();
        if (!tree) return;
        pointer_was_down_ = tree->input().pointer().down;
        if (ServerSession* session = tree->server_session) {
            if (!service.empty()) session->set_default_service(service);
            if (default_port >= 1 && default_port <= 65535 && session->get_default_port() == 6869) {
                session->set_default_port(default_port);
            }
        }
    }

    void _physics_process(double delta) override {
        (void)delta;
        SceneTree* tree = get_tree();
        if (!tree) return;
        const Input& input = tree->input();
        const bool tapped = input.pointer().down && !pointer_was_down_;
        pointer_was_down_ = input.pointer().down;
        if (menu_back_requested(input, tapped)) {
            trigger_back(tree);
            return;
        }

        ServerSession* session = tree->server_session;
        if (session && !auto_refreshed_) {
            auto_refreshed_ = true;
            if (!service.empty()) session->set_default_service(service);
            if (default_port >= 1 && default_port <= 65535 && session->get_default_port() == 6869) {
                session->set_default_port(default_port);
            }
            if (session->can_use() && session->get_mode() == ServerSession::Mode::Idle &&
                !session->has_searched()) {
                session->refresh_servers();
            }
        }
        if (session && session->is_in_room() && !room_scene.empty()) {
            tree->change_scene_to_file(room_scene);
            return;
        }

        if (!session || !session->can_use()) {
            gesture_ = Gesture::None;
            selected_ = scroll_ = 0;
            return;
        }

        const int count = row_count(*session);
        selected_ = std::min(selected_, count - 1);
        if (input.is_action_just_pressed("move_up")) selected_ = (selected_ + count - 1) % count;
        if (input.is_action_just_pressed("move_down")) selected_ = (selected_ + 1) % count;
        // Keep the selection visible, including when a refresh shortens the list.
        scroll_ = std::clamp(scroll_, std::max(0, selected_ - kVisibleBrowseRows + 1),
                            std::min(selected_, std::max(0, count - kVisibleBrowseRows)));

        if (input.get_scroll() != 0) {
            gesture_ = Gesture::None;
            wheel_remainder_ += input.get_scroll();
            const int rows = static_cast<int>(wheel_remainder_);
            wheel_remainder_ -= rows;
            scroll_to(scroll_ + rows, count);
        }
        const int clicked = process_pointer(input.pointer(), tapped, *session);
        if (clicked >= 0) {
            selected_ = clicked;
            activate_row(tree, session, selected_);
        } else if (input.is_action_just_pressed("ui_accept")) {
            gesture_ = Gesture::None;
            activate_row(tree, session, selected_);
        } else if (input.is_action_just_pressed("move_left")) {
            adjust_row(session, selected_, -1);
        } else if (input.is_action_just_pressed("move_right")) {
            adjust_row(session, selected_, 1);
        }
    }

    void _draw(Canvas& canvas) override {
        SceneTree* tree = get_tree();
        if (!tree) return;
        const ServerSession* session = tree->server_session;
        const OnlineAccount* account = tree->online;
        const Vec2 screen = tree->viewport_size;

        canvas.fill_rect({0, 0}, screen, kBg);
        canvas.fill_rect({0, 0}, {screen.x, 4}, kAccent);
        canvas.draw_text({kLeft, 14}, "SERVERS", kSand, 4);
        draw_menu_back(canvas, tree->input());

        const std::string player = account && account->is_signed_in() ? upper(account->get_display_name())
                                   : session && session->is_guest()      ? "GUEST"
                                                                         : "SIGNED OUT";
        canvas.draw_text({kLeft, 52}, "SERVICE: " + upper(service) + "   PLAYER: " + player, kMuted, 1);

        if (!session || !session->can_use()) {
            draw_unavailable(canvas, account, session);
        } else {
            draw_browse(canvas, session);
            const InputDevice device = tree->input().active_device();
            const bool scrollable = row_count(*session) > kVisibleBrowseRows;
            if (device == InputDevice::Touch || device == InputDevice::Pen) {
                canvas.draw_text({kLeft, 432}, scrollable ? "SWIPE TO SCROLL    TAP TO SELECT" : "TAP TO SELECT",
                                 kMuted);
            } else {
                const auto hint = scrollable && device == InputDevice::KeyboardMouse
                                      ? "UP/DOWN MOVE    WHEEL SCROLL    " : "UP/DOWN MOVE    ";
                draw_prompt_line_centered(canvas, screen.x, 432, hint, prompt_for_action("ui_accept", device),
                                          " SELECT", 1, kMuted, kSand);
            }
        }
        draw_local_service_badge(canvas, tree);
    }

private:
    enum class Gesture { None, Tap, Drag, Scrollbar };

    static int row_count(const ServerSession& session) {
        return 4 + static_cast<int>(session.get_listings().size());
    }

    void scroll_to(int first, int count) {
        scroll_ = std::clamp(first, 0, std::max(0, count - kVisibleBrowseRows));
        selected_ = std::clamp(selected_, scroll_, scroll_ + kVisibleBrowseRows - 1);
    }

    int row_at(Vec2 pos, int count) const {
        const real_t y = pos.y - kBrowseRowY0;
        if (pos.x < kLeft || pos.x >= kLeft + kWidth || y < 0 || y >= kListHeight) return -1;
        const int row = static_cast<int>(y / kRowStep);
        if (y - row * kRowStep >= kRowH || scroll_ + row >= count) return -1;
        return scroll_ + row;
    }

    // Only a release on the original row can activate it. A swipe may start
    // over Host or Join, and the service can replace listings during a press.
    int process_pointer(const PointerState& pointer, bool tapped, const ServerSession& session) {
        const int count = row_count(session);
        const Vec2 pos = pointer.position;
        if (tapped && pos.y >= kBrowseRowY0 && pos.y < kBrowseRowY0 + kListHeight) {
            if (pos.x >= kScrollX - 8 && pos.x < kScrollX + 18 && count > kVisibleBrowseRows) {
                gesture_ = Gesture::Scrollbar;
                const real_t height = thumb_height(count);
                const real_t top = kBrowseRowY0 + (kListHeight - height) * scroll_ / (count - kVisibleBrowseRows);
                thumb_offset_ = pos.y >= top && pos.y <= top + height ? pos.y - top : height / 2;
            } else if (pos.x >= kLeft && pos.x < kLeft + kWidth) {
                gesture_ = Gesture::Tap;
                press_pos_ = pos;
                press_scroll_ = scroll_;
                press_row_ = row_at(pos, count);
                if (press_row_ >= 4) press_id_ = session.get_listings()[press_row_ - 4].server_id;
            }
        }
        if (gesture_ == Gesture::None) return -1;
        const Vec2 delta = pos - press_pos_;
        if (gesture_ == Gesture::Tap && delta.length() >= kDragThreshold) gesture_ = Gesture::Drag;
        if (gesture_ == Gesture::Drag) {
            scroll_to(press_scroll_ - static_cast<int>(std::round(delta.y / kRowStep)), count);
        } else if (gesture_ == Gesture::Scrollbar && count > kVisibleBrowseRows) {
            const real_t fraction = (pos.y - kBrowseRowY0 - thumb_offset_) / (kListHeight - thumb_height(count));
            scroll_to(static_cast<int>(std::round(fraction * (count - kVisibleBrowseRows))), count);
        }
        if (pointer.down) return -1;
        const bool click = gesture_ == Gesture::Tap && !pointer.cancelled && press_row_ == row_at(pos, count);
        gesture_ = Gesture::None;
        if (!click || (press_row_ >= 4 && press_id_ != session.get_listings()[press_row_ - 4].server_id)) return -1;
        return press_row_;
    }

    void adjust_row(ServerSession* session, int idx, int delta) {
        if (idx == 2) session->cycle_filter_region(delta);
        if (idx == 3) session->toggle_filter_has_space();
    }

    void activate_row(SceneTree* tree, ServerSession* session, int idx) {
        switch (idx) {
            case 0:
                session->start_hosting(default_max_players);
                selected_ = 0;
                if (session->is_in_room() && !room_scene.empty()) {
                    tree->change_scene_to_file(room_scene);
                }
                break;
            case 1:
                session->refresh_servers();
                break;
            case 2:
                session->cycle_filter_region(1);
                break;
            case 3:
                session->toggle_filter_has_space();
                break;
            default: {
                const size_t listing_idx = static_cast<size_t>(idx - 4);
                if (session->join_server(listing_idx)) {
                    selected_ = 0;
                    if (!room_scene.empty()) tree->change_scene_to_file(room_scene);
                }
                break;
            }
        }
    }

    void draw_row_box(Canvas& canvas, real_t y, bool selected, Color accent) const {
        canvas.fill_rect({kLeft, y}, {kWidth, kRowH}, selected ? kPanelSelected : kPanel);
        canvas.stroke_rect({kLeft, y}, {kWidth, kRowH}, selected ? accent : kBorder);
        if (selected) canvas.fill_rect({kLeft, y}, {5, kRowH}, accent);
    }

    void draw_unavailable(Canvas& canvas, const OnlineAccount* account, const ServerSession* session) const {
        canvas.fill_rect({kLeft, 72}, {kWidth, 98}, kPanel);
        canvas.stroke_rect({kLeft, 72}, {kWidth, 98}, kBorder);
        const bool guest = session && session->is_guest();
        const std::string title = guest ? upper(session->get_status_message()) : "NOT AVAILABLE HERE";
        canvas.draw_text({kLeft + 16, 86}, title, kWarn, 2);
        const char* reason = "SIGN IN ON THE ONLINE SCREEN TO HOST OR BROWSE.";
        if (guest) {
            reason = "OPEN THE ROOM'S LINK AGAIN TO REJOIN.";
        } else if (account && account->is_signed_in() && !account->has_transport()) {
            reason = "THIS BUILD CANNOT REACH THE SERVICE YET.";
        } else if (!session) {
            reason = "THIS RUN HAS NO SERVER SESSION.";
        }
        canvas.draw_text({kLeft + 16, 120}, reason, kMuted, 1);
    }

    void draw_browse(Canvas& canvas, const ServerSession* session) const {
        canvas.fill_rect({kLeft, 70}, {kWidth, 56}, kPanel);
        canvas.stroke_rect({kLeft, 70}, {kWidth, 56}, kBorder);
        canvas.draw_text({kLeft + 16, 80}, session->is_busy() ? "SEARCHING..." : "BROWSE ROOMS", kSand, 2);
        const std::string status = session->get_status_message().empty()
                                       ? (session->has_searched() ? "NO ROOMS FOUND" : "PRESS REFRESH TO SEARCH")
                                       : upper(session->get_status_message());
        canvas.draw_text({kLeft + 16, 106}, truncate_text(status, 68), kAccent, 1);

        const auto& filter = session->get_filter();
        const auto& listings = session->get_listings();
        const int total = row_count(*session);
        const int visible = std::min(kVisibleBrowseRows, total - scroll_);
        for (int v = 0; v < visible; ++v) {
            const int idx = scroll_ + v;
            const bool selected = idx == selected_;
            const real_t y = kBrowseRowY0 + static_cast<real_t>(v) * kRowStep;
            draw_row_box(canvas, y, selected, idx == 0 ? kGood : kAccent);

            if (idx < 4) {
                std::string label;
                if (idx == 0) label = "HOST ROOM (PORT " + std::to_string(session->get_default_port()) + ")";
                else if (idx == 1) label = "REFRESH SERVERS";
                else if (idx == 2) label = "REGION: " + format_region(filter.region, "ALL");
                else label = std::string("OPEN SLOTS ONLY: ") + (filter.has_space ? "ON" : "OFF");
                canvas.draw_text({kLeft + 14, y + 11}, (selected ? "> " : "  ") + label,
                                 selected ? kSand : kMuted, 2);
            } else {
                const ServerListing& s = listings[static_cast<size_t>(idx - 4)];
                const bool is_lan = s.reach == "lan";
                const std::string tag = is_lan ? "[LAN] " : "[WAN] ";
                const std::string name = s.display_name.empty() ? s.address : upper(s.display_name);
                canvas.draw_text({kLeft + 14, y + 6}, (selected ? "> " : "  ") + tag,
                                 is_lan ? kGood : kAccent, 1);
                canvas.draw_text({kLeft + 78, y + 6}, truncate_text(name, 54), selected ? kSand : kMuted, 1);

                std::string detail = s.address + ":" + std::to_string(s.port) + "   PLAYERS " +
                                     format_players(s.players, s.max_players) + "   " +
                                     format_region(s.region, "NO REGION");
                canvas.draw_text({kLeft + 30, y + 21}, truncate_text(detail, 68),
                                 selected ? kAccent : kMuted, 1);
            }
        }
        if (total > kVisibleBrowseRows) {
            const real_t height = thumb_height(total);
            const real_t offset = (kListHeight - height) * scroll_ / (total - kVisibleBrowseRows);
            canvas.fill_rect({kScrollX, kBrowseRowY0}, {10, kListHeight}, kBorder);
            canvas.fill_rect({kScrollX, kBrowseRowY0 + offset}, {10, height}, kAccent);
            const std::string scroll_msg =
                "ITEM " + std::to_string(selected_ + 1) + " / " + std::to_string(total);
            canvas.draw_text({kLeft, 414}, scroll_msg, kMuted, 1);
        }
    }

    int selected_ = 0;
    int scroll_ = 0;
    real_t wheel_remainder_ = 0;
    Gesture gesture_ = Gesture::None;
    Vec2 press_pos_;
    int press_scroll_ = 0;
    int press_row_ = -1;
    std::string press_id_;
    real_t thumb_offset_ = 0;
    bool pointer_was_down_ = false;
    bool auto_refreshed_ = false;
};

}  // namespace

void register_servers_types(NodeRegistry& registry) { registry.add<ServersScreen>("ServersScreen"); }

}  // namespace pocket

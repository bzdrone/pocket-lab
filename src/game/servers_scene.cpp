// The Servers screen (scenes/servers.scene): browse, join, and host
// sessions against the game services backend (docs/SERVER-BROWSER.md).
// Only reachable when signed in; sends no requests when signed out.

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
constexpr real_t kBrowseRowY0 = 138.0f;
constexpr real_t kHostRowY0 = 220.0f;
constexpr real_t kJoinedRowY0 = 224.0f;
constexpr real_t kRowH = 38.0f;
constexpr real_t kRowGap = 6.0f;
constexpr int kVisibleBrowseRows = 6;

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
    ServersScreen() : Node("ServersScreen") {}

    std::string service = "pocketlab.1";
    int default_port = 6869;
    int default_max_players = 4;

protected:
    bool _set(std::string_view key, const Value& value) override {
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
        const View view = current_view(tree, session);
        const int count = row_count(view, session);
        if (count <= 0) return;

        selected_ = ((selected_ % count) + count) % count;
        if (view == View::Browse) {
            if (selected_ < scroll_) scroll_ = selected_;
            if (selected_ >= scroll_ + kVisibleBrowseRows) scroll_ = selected_ - kVisibleBrowseRows + 1;
        } else {
            scroll_ = 0;
        }

        const Input& input = tree->input();
        if (input.is_action_just_pressed("move_up")) selected_ = (selected_ + count - 1) % count;
        if (input.is_action_just_pressed("move_down")) selected_ = (selected_ + 1) % count;
        if (view == View::Browse) {
            if (selected_ < scroll_) scroll_ = selected_;
            if (selected_ >= scroll_ + kVisibleBrowseRows) scroll_ = selected_ - kVisibleBrowseRows + 1;
        }

        if (input.is_action_just_pressed("move_left")) adjust_row(view, session, selected_, -1);
        if (input.is_action_just_pressed("move_right")) adjust_row(view, session, selected_, 1);

        const bool pointer_down = input.pointer().down;
        const bool tapped = pointer_down && !pointer_was_down_;
        pointer_was_down_ = pointer_down;
        if (tapped) {
            const Vec2 pos = input.pointer().position;
            const real_t y0 = row_y0(view);
            const int visible = view == View::Browse ? std::min(kVisibleBrowseRows, count - scroll_) : count;
            for (int v = 0; v < visible; ++v) {
                const int idx = (view == View::Browse ? scroll_ : 0) + v;
                const real_t y = y0 + static_cast<real_t>(v) * (kRowH + kRowGap);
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
        const OnlineAccount* account = tree->online;
        const View view = current_view(tree, session);
        const Vec2 screen = tree->viewport_size;

        canvas.fill_rect({0, 0}, screen, kBg);
        canvas.fill_rect({0, 0}, {screen.x, 4}, kAccent);
        canvas.draw_text({kLeft, 14}, "SERVERS", kSand, 4);

        const std::string player = account && account->is_signed_in() ? upper(account->get_display_name()) : "SIGNED OUT";
        canvas.draw_text({kLeft, 52}, "SERVICE: " + upper(service) + "   PLAYER: " + player, kMuted, 1);

        if (view == View::Unavailable) {
            draw_unavailable(canvas, account, session);
        } else if (view == View::Browse) {
            draw_browse(canvas, session);
        } else if (view == View::Hosting) {
            draw_hosting(canvas, session);
        } else {
            draw_joined(canvas, session);
        }

        const InputDevice device = tree->input().active_device();
        if (device != InputDevice::Touch && device != InputDevice::Pen) {
            draw_prompt_line_centered(canvas, screen.x, 432.0f, "UP/DOWN MOVE    ",
                                      prompt_for_action("fire", device), " SELECT    ", 1, kMuted, kSand);
        }
        draw_local_service_badge(canvas, tree);
    }

private:
    enum class View { Unavailable, Browse, Hosting, Joined };

    View current_view(const SceneTree* tree, const ServerSession* session) const {
        if (!tree || !session || !session->can_use()) return View::Unavailable;
        switch (session->get_mode()) {
            case ServerSession::Mode::Idle: return View::Browse;
            case ServerSession::Mode::Hosting: return View::Hosting;
            case ServerSession::Mode::Joined: return View::Joined;
        }
        return View::Unavailable;
    }

    int row_count(View view, const ServerSession* session) const {
        switch (view) {
            case View::Unavailable: return 1;
            case View::Browse: return 4 + static_cast<int>(session ? session->get_listings().size() : 0);
            case View::Hosting: return 4;
            case View::Joined: return 2;
        }
        return 1;
    }

    real_t row_y0(View view) const {
        switch (view) {
            case View::Unavailable: return 186.0f;
            case View::Browse: return kBrowseRowY0;
            case View::Hosting: return kHostRowY0;
            case View::Joined: return kJoinedRowY0;
        }
        return kBrowseRowY0;
    }

    void adjust_row(View view, ServerSession* session, int idx, int delta) {
        if (!session) return;
        if (view == View::Browse) {
            if (idx == 2) session->cycle_filter_region(delta);
            if (idx == 3) session->toggle_filter_has_space();
        } else if (view == View::Hosting) {
            if (idx == 1) session->cycle_hosted_region(delta);
            if (idx == 2) session->adjust_hosted_players(delta);
        }
    }

    void activate_row(SceneTree* tree, View view, ServerSession* session, int idx) {
        if (view == View::Unavailable) {
            trigger_back(tree);
            return;
        }
        if (!session) return;
        if (view == View::Browse) {
            switch (idx) {
                case 0:
                    session->start_hosting(default_max_players);
                    selected_ = 0;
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
                    if (session->join_server(listing_idx)) selected_ = 0;
                    break;
                }
            }
            return;
        }
        if (view == View::Hosting) {
            switch (idx) {
                case 0:
                    session->toggle_hosted_wan_port();
                    break;
                case 1:
                    session->cycle_hosted_region(1);
                    break;
                case 2: {
                    const auto& cfg = session->get_host_config();
                    if (cfg.max_players > 0 && cfg.players >= cfg.max_players) {
                        session->adjust_hosted_players(1 - cfg.players);
                    } else {
                        session->adjust_hosted_players(1);
                    }
                    break;
                }
                case 3:
                    session->stop_hosting();
                    selected_ = 0;
                    break;
            }
            return;
        }
        if (view == View::Joined) {
            if (idx == 0) {
                session->leave_server();
                selected_ = 0;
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

    void draw_unavailable(Canvas& canvas, const OnlineAccount* account, const ServerSession* session) const {
        canvas.fill_rect({kLeft, 72}, {kWidth, 98}, kPanel);
        canvas.stroke_rect({kLeft, 72}, {kWidth, 98}, kBorder);
        canvas.draw_text({kLeft + 16, 86}, "NOT AVAILABLE HERE", kWarn, 2);
        const char* reason = "SIGN IN ON THE ONLINE SCREEN TO HOST OR BROWSE.";
        if (account && account->is_signed_in() && !account->has_transport()) {
            reason = "THIS BUILD CANNOT REACH THE SERVICE YET.";
        } else if (!session) {
            reason = "THIS RUN HAS NO SERVER SESSION.";
        }
        canvas.draw_text({kLeft + 16, 120}, reason, kMuted, 1);

        draw_row_box(canvas, 186.0f, true, kAccent);
        canvas.draw_text({kLeft + 14, 198.0f}, "> BACK", kSand, 2);
    }

    void draw_browse(Canvas& canvas, const ServerSession* session) const {
        canvas.fill_rect({kLeft, 70}, {kWidth, 56}, kPanel);
        canvas.stroke_rect({kLeft, 70}, {kWidth, 56}, kBorder);
        canvas.draw_text({kLeft + 16, 80}, session->is_busy() ? "SEARCHING..." : "BROWSE SERVERS", kSand, 2);
        const std::string status = session->get_status_message().empty()
                                       ? (session->has_searched() ? "NO SERVERS FOUND" : "PRESS REFRESH TO SEARCH")
                                       : upper(session->get_status_message());
        canvas.draw_text({kLeft + 16, 106}, truncate_text(status, 68), kAccent, 1);

        const auto& filter = session->get_filter();
        const auto& listings = session->get_listings();
        const int total = row_count(View::Browse, session);
        const int visible = std::min(kVisibleBrowseRows, total - scroll_);
        for (int v = 0; v < visible; ++v) {
            const int idx = scroll_ + v;
            const bool selected = idx == selected_;
            const real_t y = kBrowseRowY0 + static_cast<real_t>(v) * (kRowH + kRowGap);
            draw_row_box(canvas, y, selected, idx == 0 ? kGood : kAccent);

            if (idx < 4) {
                std::string label;
                if (idx == 0) label = "HOST SERVER (PORT " + std::to_string(session->get_default_port()) + ")";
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
            const std::string scroll_msg =
                "ITEM " + std::to_string(selected_ + 1) + " / " + std::to_string(total);
            canvas.draw_text({kLeft, 414}, scroll_msg, kMuted, 1);
        }
    }

    void draw_hosting(Canvas& canvas, const ServerSession* session) const {
        const auto& cfg = session->get_host_config();
        const auto& reg = session->get_registration();
        const bool active = session->is_registered();

        canvas.fill_rect({kLeft, 70}, {kWidth, 138}, kPanel);
        canvas.stroke_rect({kLeft, 70}, {kWidth, 138}, kBorder);

        std::string title = "HOSTING: REGISTERING...";
        Color title_color = kAccent;
        if (active) {
            if (reg.reach == "lan+wan") title = "HOSTING: LAN + WAN";
            else if (reg.reach == "wan") title = "HOSTING: WAN";
            else title = "HOSTING: LAN ONLY";
            title_color = kGood;
        }
        canvas.draw_text({kLeft + 16, 82}, title, title_color, 2);

        const std::string id_str = active ? reg.server_id : "PENDING";
        canvas.draw_text({kLeft + 16, 108},
                         truncate_text("ROOM: " + upper(cfg.display_name) + "   ID: " + id_str, 70),
                         kSand, 1);

        const std::string lan_str =
            active ? (reg.lan_address.empty() ? std::string("NONE")
                                              : reg.lan_address + ":" + std::to_string(reg.port))
                   : (cfg.address + ":" + std::to_string(cfg.port));
        const std::string wan_str =
            (active && reg.wan_port > 0) ? (reg.wan_address + ":" + std::to_string(reg.wan_port))
                                         : "DISABLED";
        canvas.draw_text({kLeft + 16, 126}, truncate_text("LAN: " + lan_str + "   WAN: " + wan_str, 70),
                         kMuted, 1);

        const int hb = active ? reg.refresh_after : 30;
        const std::string meta = "PLAYERS: " + format_players(cfg.players, cfg.max_players) +
                                 "   REGION: " + format_region(cfg.region, "UNSPECIFIED") +
                                 "   HEARTBEAT: " + std::to_string(hb) + "S";
        canvas.draw_text({kLeft + 16, 144}, meta, kMuted, 1);
        canvas.draw_text({kLeft + 16, 164}, "HEARTBEATS RUN IN THE BACKGROUND. GAMEPLAY TRANSPORT LATER.",
                         kMuted, 1);
        if (!session->get_status_message().empty()) {
            canvas.draw_text({kLeft + 16, 184}, truncate_text(upper(session->get_status_message()), 70),
                             kAccent, 1);
        }

        const bool direct_wan = active && reg.reach == "wan" && reg.lan_address.empty();
        const int wan_port_target =
            session->get_preferred_wan_port() > 0 ? session->get_preferred_wan_port() : cfg.port;
        std::string wan_label = "WAN PORT: WAIT FOR REGISTRATION";
        if (direct_wan) {
            wan_label = "WAN PORT: DIRECT WAN";
        } else if (active) {
            wan_label = reg.wan_port > 0
                            ? "DISABLE WAN PORT (" + std::to_string(reg.wan_port) + ")"
                            : "ENABLE WAN PORT (" + std::to_string(wan_port_target) + ")";
        }

        const std::string labels[4] = {
            wan_label,
            "REGION: " + format_region(cfg.region, "UNSPECIFIED"),
            "PLAYERS: " + format_players(cfg.players, cfg.max_players) + " (LEFT/RIGHT)",
            "STOP HOSTING",
        };
        for (int i = 0; i < 4; ++i) {
            const bool selected = i == selected_;
            const real_t y = kHostRowY0 + static_cast<real_t>(i) * (kRowH + kRowGap);
            draw_row_box(canvas, y, selected, i == 3 ? kWarn : kAccent);
            canvas.draw_text({kLeft + 14, y + 11}, (selected ? "> " : "  ") + labels[i],
                             selected ? kSand : kMuted, 2);
        }
    }

    void draw_joined(Canvas& canvas, const ServerSession* session) const {
        const auto& s = session->get_joined();
        canvas.fill_rect({kLeft, 70}, {kWidth, 138}, kPanel);
        canvas.stroke_rect({kLeft, 70}, {kWidth, 138}, kBorder);
        canvas.draw_text({kLeft + 16, 82}, "JOINED SESSION", kGood, 2);

        const std::string name = s.display_name.empty() ? s.address : upper(s.display_name);
        canvas.draw_text({kLeft + 16, 108},
                         truncate_text("SERVER: " + name + "   ID: " + s.server_id, 70), kSand, 1);
        canvas.draw_text({kLeft + 16, 126},
                         "ENDPOINT: " + s.address + ":" + std::to_string(s.port) + " (" + upper(s.reach) +
                             ")",
                         kAccent, 1);
        canvas.draw_text({kLeft + 16, 144},
                         "PLAYERS: " + format_players(s.players, s.max_players) +
                             "   REGION: " + format_region(s.region, "UNSPECIFIED"),
                         kMuted, 1);
        canvas.draw_text({kLeft + 16, 166}, "LOBBY SESSION READY. GAMEPLAY TRANSPORT NOT WIRED YET.",
                         kMuted, 1);
        if (!session->get_status_message().empty()) {
            canvas.draw_text({kLeft + 16, 184}, truncate_text(upper(session->get_status_message()), 70),
                             kAccent, 1);
        }

        const char* labels[2] = {"LEAVE SESSION", "BACK TO MENU"};
        for (int i = 0; i < 2; ++i) {
            const bool selected = i == selected_;
            const real_t y = kJoinedRowY0 + static_cast<real_t>(i) * (kRowH + kRowGap);
            draw_row_box(canvas, y, selected, i == 0 ? kWarn : kAccent);
            canvas.draw_text({kLeft + 14, y + 11}, std::string(selected ? "> " : "  ") + labels[i],
                             selected ? kSand : kMuted, 2);
        }
    }

    int selected_ = 0;
    int scroll_ = 0;
    bool pointer_was_down_ = false;
    bool auto_refreshed_ = false;
};

}  // namespace

void register_servers_types(NodeRegistry& registry) { registry.add<ServersScreen>("ServersScreen"); }

}  // namespace pocket

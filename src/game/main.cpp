// Pocket Lab.
//
//   pocket_lab [--scene NAME]
//       open a window (SDL3 or SDL2 builds) on scenes/NAME.scene, next to the
//       executable; "menu" by default. NAME may also be a path to a
//       .scene file.
//   pocket_lab [--scene NAME] --screenshot FILE [--frames N] [--fire]
//       open the window, save frame N (default 60) to FILE as a PNG (a BMP
//       in SDL2 builds), quit
//       (--fire holds fire from the start)
//   pocket_lab ... [--save-dir DIR]
//       keep saved data (local records and online sign-in) in DIR instead of the
//       per-user folder: %APPDATA%\PocketLab on Windows,
//       $XDG_DATA_HOME/PocketLab or ~/.local/share/PocketLab elsewhere
//   pocket_lab ... --host-room NAME [--players N] [--room-scene SCENE]
//   pocket_lab ... --join-room NAME
//       once signed in, host a room called NAME and open SCENE
//       (time_to_spare by default) when N members (2 to 4) are in, or join
//       that room and follow it into the game; see `scripts/pl party`
//   pocket_lab ... --autoplay
//       games that support it play the local player, pressing the same
//       actions a player would (the rally drives, shops and readies)
//   pocket_lab ... --window-tile K/N
//       place the window as number K of N (up to 4) sharing the display
//   pocket_lab ... [--watchdog SECONDS]
//       stop in the debugger, or warn, when one frame runs longer (2 s in
//       debug builds, off in release; 0 turns it off)
//   pocket_lab --replay FILE --screenshot OUT [--frames N]
//       play a session recording back to frame N, save it to OUT and quit
//   pocket_lab --headless [--scene NAME] [--frames N] [--fire]
//       run without a window, with scripted input: walk or drive right
//       and jump, or with --fire, only hold fire throughout; prints the
//       player's position and the game state at the end; headless runs
//       have no online account and send no requests
//   pocket_lab --scene townsweep|wheels_up [--record FILE | --replay FILE]
//       SDL3 keyboard and gamepad replay; exit the recording with Esc
//       --record-trace PREFIX or --validate-trace PREFIX uses two trace files

#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>

#include "engine/node2d.h"
#include "engine/online/game_services.h"
#include "engine/online/local_ip.h"
#include "engine/online/online_account.h"
#include "engine/online/score_reporter.h"
#include "engine/online/server_session.h"
#include "engine/platform_headless.h"
#include "engine/save_data.h"
#include "engine/scene_file.h"
#include "engine/scene_tree.h"
#include "features/vehicle_combat.h"
#include "engine/recording.h"
#include "game/common.h"
#include "game/online_stack.h"
#include "game/room_autopilot.h"
#include "game/scenes.h"
#include "game/town_session.h"
#include "platform/debug/frame_watchdog.h"
#include "platform/net/local_ip_system.h"
#include "platform/window_tile.h"

#if POCKET_WITH_CURL
#include "platform/curl/http_curl.h"
#endif
#ifdef __EMSCRIPTEN__
#include <random>

#include "engine/online/server_session.h"
#include "platform/web/browser_credential_store.h"
#include "platform/web/http_fetch.h"
#include "platform/web/web_loop.h"
#endif
#if POCKET_WITH_SDL3
#include "platform/sdl3/platform_sdl3.h"
namespace pocket {
std::string session_start(const std::string& path);
void run_with_history(Sdl3Platform&, SceneTree&, const std::string&, const std::string&, bool, RecordingSlot&,
                      OnlineStack*, SaveData*);
int run_sdl3_replay(SceneTree& tree, const std::string& path, bool recording,
                    const std::string& trace_prefix, bool validate_trace, const std::string& screenshot,
                    uint64_t screenshot_frame);
}
#elif POCKET_WITH_SDL2
#include "platform/sdl2/platform_sdl2.h"
#endif

using namespace pocket;

namespace {

// The folder the executable is in: where scenes/ and assets/ are copied,
// and what "res://" paths refer to.
std::string exe_dir(const char* argv0) {
    std::string exe(argv0);
    size_t slash = exe.find_last_of("/\\");
    return slash == std::string::npos ? "." : exe.substr(0, slash);
}

// A bare name means scenes/NAME.scene beside the executable.
std::string scene_path(const std::string& name, const char* argv0) {
    bool is_path = name.find_first_of("/\\") != std::string::npos ||
                   (name.size() > 6 && name.compare(name.size() - 6, 6, ".scene") == 0);
    if (is_path) return name;
    return exe_dir(argv0) + "/scenes/" + name + ".scene";
}

// Where saved data goes unless --save-dir says otherwise. Outside the
// executable's folder, so rebuilds and `pl copy` never touch it.
std::string default_save_dir() {
#ifdef _WIN32
    if (const char* appdata = std::getenv("APPDATA"); appdata && *appdata) {
        return std::string(appdata) + "\\PocketLab";
    }
#else
    if (const char* data = std::getenv("XDG_DATA_HOME"); data && *data) {
        return std::string(data) + "/PocketLab";
    }
    if (const char* home = std::getenv("HOME"); home && *home) {
        return std::string(home) + "/.local/share/PocketLab";
    }
#endif
    return "save";
}

#ifdef __EMSCRIPTEN__
// Joins the room the page's link names, as a guest.
void join_room_by_link(SceneTree& tree, const std::string& address, uint16_t port, const std::string& name) {
    std::random_device random;  // the browser's secure generator
    char id[32];
    std::snprintf(id, sizeof(id), "guest-%08x%08x", random(), random());
    const bool trying = tree.server_session->join_as_guest(id, name, address, port);
    tree.change_scene_to_file(trying ? "res://scenes/room.scene" : "res://scenes/servers.scene");
}
#endif

Node2D* find_player(SceneTree& tree) {
    auto players = tree.get_nodes_in_group("players");
    return players.empty() ? nullptr : players.front()->as_node2d();
}

int run_headless(SceneTree& tree, uint64_t frames, bool fire) {
    HeadlessPlatform platform(frames);
    if (fire) {
        platform.script_input(0, "fire", 1);
    } else {
        platform.script_input(0, "move_right", 1);
        platform.script_input(0, "move_up", 1);
        platform.script_input(30, "jump", 1);
        platform.script_input(31, "jump", 0);
        platform.script_input(90, "move_right", 0);
        platform.script_input(90, "move_up", 0);
    }

    run(platform, tree);

    std::printf("after %llu frames, %llu ticks",
                static_cast<unsigned long long>(tree.get_frame()),
                static_cast<unsigned long long>(tree.get_physics_tick()));
    if (Node2D* player = find_player(tree)) {
        std::printf(": player at (%.2f, %.2f)", static_cast<double>(player->position.x),
                    static_cast<double>(player->position.y));
    }
    // The game rules, from whichever feature nodes the scene has.
    const Match* match = find_match(&tree);
    const Score* score = find_score(&tree);
    const Lives* lives = find_lives(&tree);
    if (match || score || lives) {
        std::printf("; score %d, lives %d", score ? score->score : 0, lives ? lives->lives : 0);
        const PlayerHealth* health = find_player_health(&tree);
        if (health && health->max_health > 0) std::printf(", health %d", health->health);
        for (const HudStatus* status : find_hud_status(&tree)) {
            std::string text = status->summary_text();
            if (!text.empty()) std::printf(", %s", text.c_str());
        }
        if (match) {
            const char* phase = match->phase == Match::Phase::Won    ? "won"
                                : match->phase == Match::Phase::Lost ? "lost"
                                                                     : "playing";
            std::printf(", %s", phase);
        }
    }
    std::printf("\n");
    return 0;
}

}  // namespace

namespace pocket {

void register_game_types(NodeRegistry& registry) {
    register_engine_types(registry);
    register_common_types(registry);
    register_side_types(registry);
    register_vehicle_combat_types(registry);
    register_town_sweep_types(registry);
    register_time_to_spare_types(registry);
    register_wheels_up_types(registry);
    register_wheels_up_escape_types(registry);
    register_wheels_up_pursuit_types(registry);
    register_afterparty_types(registry);
    register_input_types(registry);
    register_menu_types(registry);
    register_online_types(registry);
    register_servers_types(registry);
    register_room_types(registry);
}

}  // namespace pocket

int main(int argc, char** argv) {
    bool headless = !POCKET_WITH_SDL3 && !POCKET_WITH_SDL2;
    uint64_t frames = 120;
    std::string scene_name = "menu";
    std::string screenshot;
    std::string save_dir;
    std::string recording_file;
    std::string replay_file;
    std::string record_trace_prefix;
    std::string validate_trace_prefix;
    std::string service_url_override;
    std::string local_ip_override;
    RoomAutopilot::Plan room_plan;
    bool autoplay = false;
    std::vector<std::string> web_origins;
    [[maybe_unused]] std::string join_address;  // web only
    [[maybe_unused]] std::string guest_name = "Guest";
    [[maybe_unused]] bool page_is_online = false;  // web only
    WindowTile window_tile;
#if defined(NDEBUG) || defined(__EMSCRIPTEN__)
    double watchdog_seconds = 0;
#else
    double watchdog_seconds = 2;  // debug builds stop in a frame this slow
#endif
    int server_port = 6869;
    int wan_port = 0;
    [[maybe_unused]] bool frames_given = false;  // read only by windowed builds
    bool fire = false;
    bool wingman = false;
    bool stepping_option = false;
    bool predict = false;
    SmoothingOptions smoothing;
    bool render_interpolation = false;
    int sim_hz = 60;
    bool replicate = false;
    bool tuned = false, delay_given = false;
    ReplicationOptions options;
    AgreedStep agreed = AgreedStep::Normal;
    [[maybe_unused]] bool auto_record = true;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--headless") == 0) {
            headless = true;
        } else if (std::strcmp(argv[i], "--frames") == 0 && i + 1 < argc) {
            frames = std::strtoull(argv[++i], nullptr, 10);
            frames_given = true;
        } else if (std::strcmp(argv[i], "--wingman") == 0) {
            wingman = true;
        } else if (std::strcmp(argv[i], "--replicate") == 0 && i + 1 < argc) {
            replicate = true;
            const std::string policy = argv[++i];
            if (policy == "full") options.policy = PredictionPolicy::Full;
            else if (policy == "p1") options.policy = PredictionPolicy::Local;
            else if (policy == "distance") options.policy = PredictionPolicy::Distance;
            else if (policy == "reduced") options.policy = PredictionPolicy::Reduced;
            else {
                std::fprintf(stderr, "--replicate expects full, p1, distance or reduced\n");
                return 2;
            }
        } else if (std::strcmp(argv[i], "--rewind-all") == 0) {
            tuned = options.rewind_all = true;
        } else if (std::strcmp(argv[i], "--repeat-inputs") == 0) {
            tuned = true;
            options.use_intent = false;
        } else if (i + 1 < argc && (std::strcmp(argv[i], "--send-hz") == 0 ||
                                    std::strcmp(argv[i], "--budget") == 0 ||
                                    std::strcmp(argv[i], "--delay") == 0)) {
            tuned = true;
            const std::string option = argv[i];
            const char* arg = argv[++i];
            unsigned n = 0;
            const auto parsed = std::from_chars(arg, arg + std::strlen(arg), n);
            if (parsed.ec != std::errc{} || *parsed.ptr || n == 0 ||
                (option == "--send-hz" && n > 60) || (option == "--delay" && n > 600)) {
                std::fprintf(stderr, "invalid value for %s\n", option.c_str());
                return 2;
            }
            if (option == "--send-hz") options.send_hz = n;
            else if (option == "--budget") options.budget = n;
            else {
                options.delay = n;
                delay_given = true;
            }
        } else if (std::strcmp(argv[i], "--predict") == 0) {
            predict = true;
        } else if (std::strcmp(argv[i], "--interp-remotes") == 0) {
            tuned = options.interpolate = true;
        } else if (std::strcmp(argv[i], "--interp-delay") == 0 && i + 1 < argc) {
            const char* arg = argv[++i];
            const auto parsed = std::from_chars(arg, arg + std::strlen(arg), options.interp_delay);
            if (parsed.ec != std::errc{} || *parsed.ptr || options.interp_delay < 1 || options.interp_delay > 60) {
                std::fprintf(stderr, "--interp-delay takes 1 to 60 ticks\n");
                return 2;
            }
            tuned = options.interpolate = true;
        } else if (std::strcmp(argv[i], "--render-interp") == 0) {
            render_interpolation = true;
        } else if (std::strcmp(argv[i], "--sim-hz") == 0 && i + 1 < argc) {
            const char* arg = argv[++i];
            const auto parsed = std::from_chars(arg, arg + std::strlen(arg), sim_hz);
            if (parsed.ec != std::errc{} || *parsed.ptr || sim_hz < 20 || sim_hz > 120) {
                std::fprintf(stderr, "--sim-hz takes 20 to 120\n");
                return 2;
            }
        } else if (std::strcmp(argv[i], "--smooth") == 0) {
            smoothing.on = true;
        } else if (std::strcmp(argv[i], "--smooth-rate") == 0 && i + 1 < argc) {
            const char* arg = argv[++i];
            unsigned rate = 0;
            const auto parsed = std::from_chars(arg, arg + std::strlen(arg), rate);
            if (parsed.ec != std::errc{} || *parsed.ptr || rate < 1 || rate > 1000) {
                std::fprintf(stderr, "--smooth-rate takes 1 to 1000\n");
                return 2;
            }
            smoothing.on = true;
            smoothing.remote_rate = static_cast<real_t>(rate);
        } else if (std::strcmp(argv[i], "--agreed-step") == 0 && i + 1 < argc) {
            stepping_option = true;
            const std::string mode = argv[++i];
            if (mode == "normal") agreed = AgreedStep::Normal;
            else if (mode == "fixed") agreed = AgreedStep::Fixed;
            else if (mode == "jitter") agreed = AgreedStep::Jitter;
            else {
                std::fprintf(stderr, "--agreed-step expects normal, fixed or jitter\n");
                return 2;
            }
        } else if (std::strcmp(argv[i], "--no-auto-record") == 0) {
            auto_record = false;
        } else if (std::strcmp(argv[i], "--fire") == 0) {
            fire = true;
        } else if (std::strcmp(argv[i], "--screenshot") == 0 && i + 1 < argc) {
            screenshot = argv[++i];
        } else if (std::strcmp(argv[i], "--scene") == 0 && i + 1 < argc) {
            scene_name = argv[++i];
        } else if (std::strcmp(argv[i], "--save-dir") == 0 && i + 1 < argc) {
            save_dir = argv[++i];
        } else if (std::strcmp(argv[i], "--record") == 0 && i + 1 < argc && *argv[i + 1] != '\0') {
            recording_file = argv[++i];
        } else if (std::strcmp(argv[i], "--replay") == 0 && i + 1 < argc && *argv[i + 1] != '\0') {
            replay_file = argv[++i];
        } else if (std::strcmp(argv[i], "--record-trace") == 0 && i + 1 < argc && *argv[i + 1] != '\0') {
            record_trace_prefix = argv[++i];
        } else if (std::strcmp(argv[i], "--validate-trace") == 0 && i + 1 < argc && *argv[i + 1] != '\0') {
            validate_trace_prefix = argv[++i];
        } else if (std::strcmp(argv[i], "--service-url") == 0 && i + 1 < argc) {
            service_url_override = argv[++i];
            if (!is_allowed_service_url(service_url_override)) {
                std::fprintf(stderr, "--service-url must be https:// or localhost/127.0.0.1 http://\n");
                return 2;
            }
        } else if ((std::strcmp(argv[i], "--host-room") == 0 || std::strcmp(argv[i], "--join-room") == 0) &&
                   i + 1 < argc) {
            const bool hosting = std::strcmp(argv[i], "--host-room") == 0;
            const std::string name = argv[++i];
            bool plain = !name.empty() && name.size() <= 32;
            for (const char ch : name) plain = plain && ch > 0x20 && ch < 0x7f;
            if (!plain) {
                std::fprintf(stderr, "room names are 1 to 32 printable characters without spaces\n");
                return 2;
            }
            (hosting ? room_plan.host_room : room_plan.join_room) = name;
        } else if (std::strcmp(argv[i], "--web-origin") == 0 && i + 1 < argc) {
            const std::string origin = argv[++i];
            const size_t host = origin.starts_with("https://") ? 8 : origin.starts_with("http://") ? 7 : 0;
            if (!host || origin.size() == host || origin.find('/', host) != std::string::npos) {
                std::fprintf(stderr, "--web-origin takes a page's address without its path, such as https://example.com\n");
                return 2;
            }
            web_origins.push_back(origin);
#ifdef __EMSCRIPTEN__
        } else if (std::strcmp(argv[i], "--join") == 0 && i + 1 < argc) {
            join_address = argv[++i];
        } else if (std::strcmp(argv[i], "--guest-name") == 0 && i + 1 < argc) {
            guest_name = argv[++i];
        } else if (std::strcmp(argv[i], "--online") == 0) {
            page_is_online = true;
#endif
        } else if (std::strcmp(argv[i], "--autoplay") == 0) {
            autoplay = true;
        } else if (std::strcmp(argv[i], "--watchdog") == 0 && i + 1 < argc) {
            char* end = nullptr;
            watchdog_seconds = std::strtod(argv[++i], &end);
            if (!end || *end || watchdog_seconds < 0) {
                std::fprintf(stderr, "--watchdog takes seconds, 0 to turn it off\n");
                return 2;
            }
        } else if (std::strcmp(argv[i], "--window-tile") == 0 && i + 1 < argc) {
            if (!parse_window_tile(argv[++i], &window_tile)) {
                std::fprintf(stderr, "--window-tile takes K/N, window K of N (up to 4)\n");
                return 2;
            }
        } else if (std::strcmp(argv[i], "--room-scene") == 0 && i + 1 < argc && *argv[i + 1] != '\0') {
            room_plan.scene = argv[++i];
        } else if (std::strcmp(argv[i], "--players") == 0 && i + 1 < argc) {
            const char* arg = argv[++i];
            int players = 0;
            const auto parsed = std::from_chars(arg, arg + std::strlen(arg), players);
            if (parsed.ec != std::errc{} || *parsed.ptr || players < 2 || players > 4) {
                std::fprintf(stderr, "--players takes 2 to 4\n");
                return 2;
            }
            room_plan.players = players;
        } else if (std::strcmp(argv[i], "--local-ip") == 0 && i + 1 < argc && *argv[i + 1] != '\0') {
            local_ip_override = argv[++i];
        } else if ((std::strcmp(argv[i], "--server-port") == 0 || std::strcmp(argv[i], "--wan-port") == 0) &&
                   i + 1 < argc) {
            const std::string option = argv[i];
            const char* arg = argv[++i];
            unsigned port_val = 0;
            const auto parsed = std::from_chars(arg, arg + std::strlen(arg), port_val);
            if (parsed.ec != std::errc{} || *parsed.ptr || port_val < 1 || port_val > 65535) {
                std::fprintf(stderr, "invalid port for %s\n", option.c_str());
                return 2;
            }
            if (option == "--server-port") server_port = static_cast<int>(port_val);
            else wan_port = static_cast<int>(port_val);
        } else {
            std::fprintf(stderr,
                         "usage: %s [--scene NAME|PATH] [--headless | --screenshot FILE] [--frames N]"
                         " [--wingman] [--agreed-step normal|fixed|jitter] [--predict | --replicate full|p1|distance|reduced]"
                         " [--smooth] [--smooth-rate N] [--render-interp] [--sim-hz N] [--send-hz N] [--budget BYTES] [--delay TICKS] [--interp-remotes] [--interp-delay TICKS] [--rewind-all] [--repeat-inputs]"
                         " [--save-dir DIR] [--service-url URL] [--server-port PORT] [--wan-port PORT] [--local-ip IP]"
                         " [--web-origin URL]..."
                         " [--host-room NAME [--players N] | --join-room NAME] [--room-scene NAME] [--autoplay]"
                         " [--no-auto-record] [--record FILE | --replay FILE]"
                         " [--record-trace PREFIX | --validate-trace PREFIX] [--watchdog SECONDS] [--window-tile K/N]\n",
                         argv[0]);
            return 2;
        }
    }
    const FrameWatchdog watchdog(watchdog_seconds);

    if ((tuned && !replicate) || (predict && replicate)) {
        std::fprintf(stderr, "Replication options require --replicate without --predict\n");
        return 2;
    }
    if ((smoothing.on || render_interpolation || sim_hz != 60) && !predict && !replicate) {
        std::fprintf(stderr, "Smoothing, --render-interp and --sim-hz require --predict or --replicate\n");
        return 2;
    }
    if (replicate && options.send_hz > static_cast<unsigned>(sim_hz)) {
        std::fprintf(stderr, "--send-hz can't be higher than --sim-hz\n");
        return 2;
    }
    if (replicate && !stepping_option) agreed = AgreedStep::Fixed;
    if (delay_given && agreed != AgreedStep::Fixed) {
        std::fprintf(stderr, "--delay requires fixed stepping\n");
        return 2;
    }
    const bool town_experiment = wingman || stepping_option || predict || replicate;
    if (town_experiment && (scene_name != "townsweep" || !recording_file.empty() || !replay_file.empty())) {
        std::fprintf(stderr, "Town session options require --scene townsweep without SDL recording or playback\n");
        return 2;
    }
    bool session_replay = false;
#if POCKET_WITH_SDL3
    if (!replay_file.empty()) {
        const auto first = session_start(replay_file);
        if (!first.empty()) {
            scene_name = first;
            session_replay = true;
        }
    }
#endif
    const bool replay_experiment = !recording_file.empty() || !replay_file.empty();
    if (replay_experiment &&
        (!POCKET_WITH_SDL3 || (!recording_file.empty() && !replay_file.empty()) ||
         (!session_replay && scene_name != "townsweep" && scene_name != "wheels_up") || headless || fire ||
         ((frames_given || !screenshot.empty()) && (replay_file.empty() || screenshot.empty())) ||
         !save_dir.empty())) {
        std::fprintf(stderr, "use --scene townsweep or --scene wheels_up with either --record FILE or --replay FILE "
                             "(SDL3 windowed); a replay may add --screenshot FILE [--frames N]\n");
        return 2;
    }

    if (window_tile.count && (!POCKET_WITH_SDL3 || headless || replay_experiment)) {
        std::fprintf(stderr, "--window-tile needs a live SDL3 window\n");
        return 2;
    }

    // Replay probes are progress: show each line as it is written, even
    // when output goes to a file.
    if (replay_experiment) std::setvbuf(stdout, nullptr, _IONBF, 0);

    const bool validate_trace = !validate_trace_prefix.empty();
    if ((validate_trace && (replay_file.empty() || !record_trace_prefix.empty())) ||
        (!record_trace_prefix.empty() && !replay_experiment)) {
        std::fprintf(stderr, "use --record-trace with --record or --replay, "
                             "or --validate-trace with --replay only\n");
        return 2;
    }

    NodeRegistry registry;
    register_game_types(registry);
    if (!headless && !replay_experiment && !town_experiment && save_dir.empty()) save_dir = default_save_dir();
    FileSaveData saves(save_dir);
    // Session recordings record every outside answer through this slot.
    RecordingSlot recording_slot;
    RecordedSaveData recorded_saves(&saves, &recording_slot);
    std::unique_ptr<HttpTransport> transport;
    std::unique_ptr<OnlineStack> online;
    SceneTree tree(sim_hz);
    tree.service_url_override = service_url_override;
    tree.autoplay = autoplay;
    if (!headless && !replay_experiment && !town_experiment) tree.saves = &recorded_saves;
    TownSession* experiment = nullptr;
    if (town_experiment) {
        auto* session = replicate ? tree.get_root()->add_child<TownSession>(wingman, agreed, options)
                                  : tree.get_root()->add_child<TownSession>(wingman, agreed, predict);
        session->set_smoothing(smoothing);
        session->set_render_interpolation(render_interpolation);
        if (replicate) experiment = session;
    }
    tree.registry = &registry;
    tree.res_root = exe_dir(argv[0]);
    tree.get_root()->add_child<DebugToggles>();
    const bool launched_from_menu =
        scene_name == "menu" || scene_name == "menu.scene" ||
        (scene_name.size() >= 11 &&
         scene_name.compare(scene_name.size() - 11, 11, "/menu.scene") == 0) ||
        (scene_name.size() >= 11 &&
         scene_name.compare(scene_name.size() - 11, 11, "\\menu.scene") == 0);
#ifdef __EMSCRIPTEN__
    // The page says whether players can sign in at its address.
    tree.has_online = page_is_online;
    tree.has_servers = false;
    tree.can_quit = false;
#endif
    add_back_navigator(tree.get_root(), launched_from_menu || !tree.can_quit);
    SceneError error;
    // The replay fixture stays on the original arena as the playable game grows.
    const std::string path = replay_experiment && !session_replay && scene_name == "townsweep" ? "res://scenes/towns/old_town.scene"
                                               : scene_path(scene_name, argv[0]);
    if (!tree.change_scene_now(path, &error)) {
        std::fprintf(stderr, "%s\n", error.to_string().c_str());
        return 2;
    }

    if (headless) {
        const int result = run_headless(tree, frames, fire);
        if (experiment) {
            const auto& s = experiment->replication()->stats();
            std::printf("replication: packets=%llu bytes=%llu peak=%zu deferred=%llu creates=%llu removes=%llu "
                        "rewinds=%llu steps=%llu half=%llu orders=%llu views=%llu held=%llu checkpoint=%zu pack_us=%.1f restore_us=%.1f predict_us=%.1f worst_rollback_us=%.1f worst_us=%.1f\n",
                        static_cast<unsigned long long>(s.packets), static_cast<unsigned long long>(s.bytes),
                        s.peak_packet, static_cast<unsigned long long>(s.deferred),
                        static_cast<unsigned long long>(s.creates), static_cast<unsigned long long>(s.removes),
                        static_cast<unsigned long long>(s.rewinds), static_cast<unsigned long long>(s.steps),
                        static_cast<unsigned long long>(s.half_steps), static_cast<unsigned long long>(s.orders),
                        static_cast<unsigned long long>(s.views), static_cast<unsigned long long>(s.held_views),
                        s.checkpoint_bytes, s.save_us, s.restore_us, s.predict_us, s.worst_rollback_us, s.worst_us);
        }
        return result;
    }
#if POCKET_WITH_SDL3
    if (replay_experiment) {
        const bool recording = !recording_file.empty();
        const std::string& trace_prefix = validate_trace ? validate_trace_prefix : record_trace_prefix;
        return run_sdl3_replay(tree, recording ? recording_file : replay_file, recording,
                               trace_prefix, validate_trace, recording ? std::string() : screenshot,
                               frames_given ? static_cast<uint64_t>(frames) : 60);
    }
#endif

    // The installation's online account. Signed out, it sends nothing; a
    // build without a transport still reads a sign-in copied to it.
#ifndef __EMSCRIPTEN__
    if (!town_experiment) {
#if POCKET_WITH_CURL
        auto curl = std::make_unique<CurlTransport>();
        if (curl->is_ready()) transport = std::move(curl);
#endif
        std::unique_ptr<LocalIpProvider> local_ip;
        if (!local_ip_override.empty()) local_ip = std::make_unique<FixedLocalIpProvider>(local_ip_override);
        else local_ip = std::make_unique<SystemLocalIpProvider>();
        online = std::make_unique<OnlineStack>(recording_slot, transport.get(), std::move(local_ip),
                                               std::make_unique<FileCredentialStore>(save_dir + "/online-credential"),
                                               OnlineStack::Settings{server_port, wan_port, service_url_override, room_plan, autoplay,
                                                                      std::move(web_origins)});
        online->account().load();
        online->add_nodes(tree, recorded_saves, screenshot.empty());
    }
#else
    // An online page has an account. A link to a room needs none: elsewhere
    // it brings in only the room and match nodes.
    if (page_is_online || !join_address.empty()) {
        OnlineStack::Settings settings;
        settings.autoplay = autoplay;
        settings.service_url_override = service_url_override;
        if (page_is_online) transport = std::make_unique<FetchTransport>();
        online = std::make_unique<OnlineStack>(recording_slot, transport.get(), nullptr,
                                               std::make_unique<BrowserCredentialStore>(), std::move(settings));
        if (page_is_online) online->account().load();
        online->add_nodes(tree, recorded_saves);
    }
    if (!join_address.empty()) {
        join_room_by_link(tree, join_address, static_cast<uint16_t>(server_port), guest_name);
    }
#endif

#if POCKET_WITH_SDL3 || POCKET_WITH_SDL2
#if POCKET_WITH_SDL3
    Sdl3Platform platform;
    if (!platform.init("Pocket Lab", exe_dir(argv[0]), 1, window_tile)) return 1;
#else
    Sdl2Platform platform;
    if (!platform.init("Pocket Lab", exe_dir(argv[0]))) return 1;
#endif
    if (!screenshot.empty()) platform.request_screenshot(screenshot, frames_given ? frames : 60);
    // Held from the start; real key events can still change it.
    if (fire) tree.input().press("fire");
#ifdef __EMSCRIPTEN__
    run_in_browser(platform, tree);
#elif POCKET_WITH_SDL3
    if (!fire && !town_experiment) {
        run_with_history(platform, tree, save_dir, launched_from_menu ? "menu" : scene_name,
                         auto_record && screenshot.empty() && !frames_given, recording_slot, online.get(),
                         &recorded_saves);
    } else {
        run(platform, tree);
    }
#else
    run(platform, tree);
#endif
#endif
    if (tree.server_session) tree.server_session->shutdown();
    return 0;
}

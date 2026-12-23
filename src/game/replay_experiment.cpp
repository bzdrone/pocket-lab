#include <cstdio>
#include <ctime>
#include "engine/online/online_account.h"
#include "engine/recording.h"
#include "game/online_stack.h"
#include "game/session.h"
#include "game/scenes.h"
#include "engine/scene_file.h"
#include <filesystem>
#include <memory>
#include <string>

#include "engine/scene_tree.h"
#include "engine/trace.h"
#include "features/vehicle_combat.h"
#include "game/common.h"
#include "game/replay_history.h"
#include "engine/node2d.h"
#include "platform/sdl3/platform_sdl3.h"

namespace pocket {
namespace {

void print_replay_probe(SceneTree& tree) {
    std::printf("replay probe: frame %llu tick %llu",
                static_cast<unsigned long long>(tree.get_frame()),
                static_cast<unsigned long long>(tree.get_physics_tick()));
    const auto players = tree.get_nodes_in_group("players");
    if (!players.empty()) {
        if (const ControlledVehicle* player = as_controlled_vehicle(players.front())) {
            std::printf(" position=(%a,%a) heading=%a health=%d", static_cast<double>(player->position.x),
                        static_cast<double>(player->position.y), static_cast<double>(player->heading),
                        player->get_health());
        } else if (auto* body = players.front()->as_node2d()) {
            std::printf(" %s position=(%a,%a) heading=%a", body->get_name().c_str(),
                        static_cast<double>(body->position.x), static_cast<double>(body->position.y),
                        static_cast<double>(body->rotation));
        }
    }
    if (const Score* score = find_score(&tree)) std::printf(" score=%d", score->score);
    if (const Lives* lives = find_lives(&tree)) std::printf(" lives=%d", lives->lives);
    if (const Match* match = find_match(&tree)) std::printf(" phase=%d", static_cast<int>(match->phase));
    for (const HudStatus* status : find_hud_status(&tree)) {
        const std::string text = status->summary_text();
        if (!text.empty()) std::printf(" %s", text.c_str());
    }
    std::printf("\n");
}

bool same_path(const std::string& first, const std::string& second) {
    std::error_code ec;
    if (std::filesystem::equivalent(first, second, ec)) return true;
    const auto a = std::filesystem::absolute(first, ec);
    if (ec) return false;
    const auto b = std::filesystem::absolute(second, ec);
    return !ec && a.lexically_normal() == b.lexically_normal();
}

std::unique_ptr<Trace> open_trace(const std::string& path, bool validate) {
    std::unique_ptr<Trace> trace;
    if (validate) trace = std::make_unique<ValidatingTrace>();
    else trace = std::make_unique<RecordingTrace>();
    if (!trace->open(path)) {
        std::fprintf(stderr, "%s: %s\n", path.c_str(), trace->get_error().c_str());
        return nullptr;
    }
    return trace;
}

bool finish_trace(Trace* trace, const std::string& path) {
    if (!trace || trace->finish()) return true;
    std::fprintf(stderr, "%s: %s\n", path.c_str(), trace->get_error().c_str());
    return false;
}

// Session recordings identify built-in start scenes by stable IDs. Never
// load a scene path supplied by a recording.
struct StartScene { const char* file; const char* root; const char* title; };
constexpr StartScene scenes[] = {
    {"menu", "Menu", "MENU"}, {"wheels_up", "WheelsUp", "WHEELS UP"},
    {"wheels_up_flight", "HalberdField", "FLIGHT"}, {"townsweep", "TownSweepTour", "TOWN SWEEP"},
    {"time_to_spare", "TimeToSpare", "RALLY"}, {"side", "Side", "SIDE YARD"},
    {"input", "Input", "INPUT"}, {"online", "Online", "ONLINE"}
};

uint8_t scene_id(std::string_view name) {
    for (size_t i = 0; i < std::size(scenes); ++i)
        if (name == scenes[i].file) return static_cast<uint8_t>(i + 1);
    return 0;
}

uint8_t online_view(const OnlineAccount* account) {
    if (!account) return 0;
    const auto state = account->get_state();
    return SessionState::Available | (account->has_transport() ? SessionState::Connected : 0) |
           (state == OnlineAccount::State::Working ? SessionState::Working : 0) |
           (state == OnlineAccount::State::SignedIn ? SessionState::SignedIn : 0) |
           (account->is_posting_result() ? SessionState::Posting : 0);
}

using Screen = SessionState::Screen;
namespace fs = std::filesystem;

// The online services of a playback tree, answering from the recording.
// Older recordings carry no answers and play back offline, as recorded.
class PlaybackOnline {
public:
    explicit PlaybackOnline(SceneTree& tree) : tree_(tree) {}
    ~PlaybackOnline() {
        slot_.end();
        if (stack_) stack_->remove_nodes(tree_);
        if (saves_) tree_.saves = nullptr;
    }

    // Call where the live run started its recording.
    bool open(Sdl3Replay& replay) {
        if (!replay.records_sources()) return true;
        slot_.begin(&replay);
        stack_ = std::make_unique<OnlineStack>(slot_);
        if (!stack_->settings().record(replay)) return false;
        saves_ = std::make_unique<RecordedSaveData>(nullptr, &slot_);
        tree_.saves = saves_.get();
        return true;
    }

    // Call after loading the starting scene, as the live run did.
    void add_nodes() {
        if (stack_) stack_->add_nodes(tree_, *saves_);
    }

private:
    SceneTree& tree_;
    RecordingSlot slot_;
    std::unique_ptr<RecordedSaveData> saves_;
    std::unique_ptr<OnlineStack> stack_;
};

class Playback {
public:
    bool open(const fs::path& path, const SceneTree& live) {
        if (!reader_.open_playback(path.string()) || !online_.open(reader_.replay())) return false;
        const auto id = reader_.replay().scene();
        if (id > std::size(scenes)) return false;
        // Legacy automatic recordings always start in Wheels Up.
        const auto& first = scenes[id ? id - 1 : 1];
        tree.registry = live.registry;
        tree.res_root = live.res_root;
        tree.get_root()->add_child<DebugToggles>();
        add_back_navigator(tree.get_root(), id == 1);
        state_ = tree.get_root()->add_child<SessionState>();
        state_->playback = true;
        SceneError error;
        if (!tree.change_scene_now(std::string("res://scenes/") + first.file + ".scene", &error)) return false;
        online_.add_nodes();
        return true;
    }

    bool advance(double elapsed) {
        // Wall time paces presentation. Only recorded time drives physics.
        budget_ += elapsed;
        for (int n = 0; n < 128 && budget_ >= 0; ++n) {
            double dt = 0;
            if (!reader_.begin_frame(tree.input(), dt)) return false;
            if (!reader_.replay().sync_view(tree.input(), state_->online)) return false;
            tree.advance(dt);
            budget_ -= dt;
            if (tree.is_quitting() || state_->screen == Screen::Open) return false;
        }
        return true;
    }

    bool complete() { return reader_.replay().finish(); }
    SceneTree tree;

private:
    Sdl3Platform reader_;
    SessionState* state_ = nullptr;
    double budget_ = 0;
    PlaybackOnline online_{tree};  // last, so it goes first
};

class SessionManager {
public:
    SessionManager(Sdl3Platform& platform, SceneTree& tree, const std::string& save_dir, bool record,
                   RecordingSlot& slot, OnlineStack* online, SaveData* saves)
        : platform_(platform), tree_(tree), folder_(fs::path(save_dir) / "replays" / "auto"),
          state_(*tree.get_root()->add_child<SessionState>()), slot_(slot), online_(online), saves_(saves),
          record_(record) {}

    void run(uint8_t start_id) {
        start(start_id);
        double dt = 0;
        while (!tree_.is_quitting() && platform_.begin_frame(tree_.input(), dt)) {
            if (viewer_) {
                auto& input = tree_.input();
                const auto& p = input.pointer();
                const bool stop = input.is_action_just_pressed("ui_cancel") ||
                                  (p.down && !held_ && p.position.y >= 450 && p.position.x >= 570);
                held_ = p.down;
                input.end_physics_tick();
                if (!stop && viewer_->advance(dt)) {
                    platform_.end_frame(viewer_->tree);
                    continue;
                }
                if (!stop && !viewer_->complete()) state_.message = "INCOMPLETE OR INCOMPATIBLE RECORDING";
                viewer_.reset();
                platform_.viewing = false;
                for (int i = 0; i < kAudioTracks; ++i) tree_.audio().stop_track(i, 0);
                state_.screen = Screen::Library;
                platform_.end_frame(tree_);
                continue;
            }
            if (!pending_.empty()) {
                auto& replay = platform_.replay();
                const auto& root = tree_.get_current_scene()->get_name();
                for (size_t i = 0; i < std::size(scenes); ++i)
                    if (root == scenes[i].root) replay.visited |= 1u << i;
                duration_ += dt;
                replay.seconds = static_cast<uint32_t>(duration_);
                uint8_t flags = online_view(tree_.online);
                if (!replay.sync_view(tree_.input(), flags)) close();
            }
            tree_.advance(dt);
            switch (state_.screen) {
                case Screen::Open:
                    close();
                    // Nothing online runs while recordings are browsed and
                    // played: leave any room, settle requests, hold reports.
                    if (online_) online_->remove_nodes(tree_);
                    list();
                    state_.screen = Screen::Library;
                    break;
                case Screen::Return: {
                    state_.screen = Screen::Live;
                    SceneError error;
                    const bool menu = tree_.change_scene_now("res://scenes/menu.scene", &error);
                    if (online_ && saves_) online_->add_nodes(tree_, *saves_, online_->has_services());
                    if (menu) start(1);
                    break;
                }
                case Screen::Play:
                    state_.message.clear();
                    viewer_ = std::make_unique<Playback>();
                    if (viewer_->open(files_[state_.selected], tree_)) {
                        platform_.viewing = true;
                        held_ = tree_.input().pointer().down;
                        continue;
                    }
                    viewer_.reset();
                    state_.message = "COULD NOT OPEN RECORDING";
                    state_.screen = Screen::Library;
                    break;
                default: break;
            }
            platform_.end_frame(tree_);
        }
        close();
    }

private:
    void list() {
        files_.clear();
        state_.entries.clear();
        state_.message.clear();
        state_.selected = 0;
        std::error_code ec;
        std::vector<std::pair<fs::file_time_type, fs::path>> recent;
        for (fs::directory_iterator it(folder_, ec), end; !ec && it != end; it.increment(ec)) {
            const auto path = it->path();
            if (path.extension() == ".replay" && fs::is_regular_file(it->symlink_status(ec)) &&
                Sdl3Replay::managed_file(path.string())) recent.emplace_back(it->last_write_time(ec), path);
        }
        std::sort(recent.begin(), recent.end(), std::greater<>());
        for (const auto& [stamp, path] : recent) {
            files_.push_back(path);
            Sdl3Replay info;
            std::string detail;
            if (!info.open_replay(path.string())) detail = "UNREADABLE";
            else if (!info.scene()) detail = "WHEELS UP";
            else {
                for (size_t i = 0; i < std::size(scenes); ++i) {
                    if (!(info.visited & (1u << i))) continue;
                    if (!detail.empty()) detail += " / ";
                    detail += scenes[i].title;
                }
            }
            char date[32] = "SESSION";
            const auto time = std::chrono::system_clock::to_time_t(
                std::chrono::time_point_cast<std::chrono::system_clock::duration>(
                    fs::file_time_type::clock::to_sys(stamp)));
            if (auto* local = std::localtime(&time)) std::strftime(date, sizeof date, "%Y-%m-%d  %H:%M:%S", local);
            char label[80];
            std::snprintf(label, sizeof label, "%s    %02u:%02u", date, info.seconds / 60, info.seconds % 60);
            state_.entries.push_back({info.scene() ? label : date, detail.substr(0, 67)});
        }
    }

    void start(uint8_t scene) {
        if (!record_ || !scene) return;
        duration_ = 0;
        std::error_code ec;
        fs::create_directories(folder_, ec);
        if (ec || fs::is_symlink(folder_, ec) || ec) {
            std::fprintf(stderr, "automatic replay folder unavailable\n");
            return;
        }
        trim_replay_history(folder_);
        const auto stamp = std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        auto path = folder_ / ("session-" + std::to_string(stamp) + ".part");
        if (fs::exists(path, ec) || ec || !platform_.start_capture(path.string(), tree_.get_physics_remainder(), scene)) {
            std::fprintf(stderr, "could not start automatic recording\n");
            return;
        }
        pending_ = path;
        auto& replay = platform_.replay();
        slot_.begin(&replay);
        OnlineStack::Settings settings = online_ ? online_->settings() : OnlineStack::Settings{};
        settings.record(replay);
    }

    void close() {
        if (pending_.empty()) return;
        slot_.end();
        std::error_code ec;
        auto final = pending_;
        final.replace_extension(".replay");
        if (platform_.finish_capture() && !fs::exists(final, ec) && !ec) {
            fs::rename(pending_, final, ec);
            if (!ec) {
                std::printf("saved replay: %s\n", final.string().c_str());
                trim_replay_history(folder_);
            }
        }
        if (fs::exists(pending_, ec)) {
            std::fprintf(stderr, "automatic replay incomplete\n");
            fs::remove(pending_, ec);
        }
        pending_.clear();
    }

    Sdl3Platform& platform_;
    SceneTree& tree_;
    std::filesystem::path folder_, pending_;
    SessionState& state_;
    RecordingSlot& slot_;
    OnlineStack* online_;
    SaveData* saves_;
    std::vector<fs::path> files_;
    std::unique_ptr<Playback> viewer_;
    double duration_ = 0;
    bool record_;
    bool held_ = false;
};

}  // namespace

std::string session_start(const std::string& path) {
    Sdl3Replay info;
    if (!info.open_replay(path) || !info.scene() || info.scene() > std::size(scenes)) return {};
    return scenes[info.scene() - 1].file;
}

void run_with_history(Sdl3Platform& platform, SceneTree& tree, const std::string& save_dir,
                      const std::string& scene, bool record, RecordingSlot& slot, OnlineStack* online,
                      SaveData* saves) {
    SessionManager manager(platform, tree, save_dir, record, slot, online, saves);
    manager.run(scene_id(scene));
}

// With `screenshot`, plays back up to frame `screenshot_frame`, saves what
// the window showed there and stops.
int run_sdl3_replay(SceneTree& tree, const std::string& path, bool recording,
                    const std::string& trace_prefix, bool validate_trace, const std::string& screenshot,
                    uint64_t screenshot_frame) {
    Sdl3Platform platform;
    Sdl3Replay& replay = platform.replay();
    const std::string sim_path = trace_prefix + ".sim.trace";
    const std::string local_path = trace_prefix + ".local.trace";
    if (!trace_prefix.empty() &&
        (same_path(path, sim_path) || same_path(path, local_path) || same_path(sim_path, local_path))) {
        std::fprintf(stderr, "the replay file and the two trace files must have separate paths\n");
        return 2;
    }
    if (!(recording ? replay.open_recording(path) : replay.open_replay(path))) {
        std::fprintf(stderr, "%s: %s\n", path.c_str(), replay.get_error());
        return 1;
    }
    if (!replay.scene()) {
        if (Match* match = find_match(&tree)) match->auto_reload = false;
    } else if (replay.scene() > std::size(scenes)) {
        std::fprintf(stderr, "invalid replay scene\n");
        return 1;
    }
    std::unique_ptr<Trace> sim;
    std::unique_ptr<Trace> local;
    if (!trace_prefix.empty()) {
        sim = open_trace(sim_path, validate_trace);
        if (!sim) return 1;
        local = open_trace(local_path, validate_trace);
        if (!local) return 1;
    }
    if (!platform.init("Pocket Lab", tree.res_root)) {
        if (const char* error = replay.get_error()) std::fprintf(stderr, "%s: %s\n", path.c_str(), error);
        return 1;
    }
    tree.sim_trace = sim.get();
    tree.local_trace = local.get();
    if (!screenshot.empty()) platform.request_screenshot(screenshot, screenshot_frame);
    PlaybackOnline online(tree);
    if (replay.scene()) {
        if (!online.open(replay)) {
            std::fprintf(stderr, "%s: %s\n", path.c_str(), replay.get_error());
            return 1;
        }
        online.add_nodes();
        auto* state = tree.get_root()->add_child<SessionState>();
        state->playback = true;
        double dt = 0;
        while (!tree.is_quitting() && state->screen == Screen::Live &&
               platform.begin_frame(tree.input(), dt) && replay.sync_view(tree.input(), state->online)) {
            tree.advance(dt);
            if (tree.has_trace_error()) break;
            platform.end_frame(tree);
            if (tree.get_frame() % 60 == 0) print_replay_probe(tree);
        }
    } else {
        run(platform, tree, [](SceneTree& frame) {
            if (frame.get_frame() % 60 == 0) print_replay_probe(frame);
        });
    }
    tree.sim_trace = nullptr;
    tree.local_trace = nullptr;
    // If a trace stopped the run, don't hide its first mismatch behind the
    // expected leftover data in the other trace or in the input recording.
    if (sim && sim->has_error()) {
        finish_trace(sim.get(), sim_path);
        return 1;
    }
    if (local && local->has_error()) {
        finish_trace(local.get(), local_path);
        return 1;
    }
    if (!screenshot.empty()) {
        // Stopped early on purpose: only a mismatch so far is an error.
        if (const char* error = replay.get_error()) {
            std::fprintf(stderr, "%s: %s\n", path.c_str(), error);
            return 1;
        }
        print_replay_probe(tree);
        return 0;
    }
    if (!replay.finish()) {
        std::fprintf(stderr, "%s: %s\n", path.c_str(), replay.get_error());
        return 1;
    }
    if (!finish_trace(sim.get(), sim_path) || !finish_trace(local.get(), local_path)) return 1;
    if (sim) {
        std::printf("traces %s: %s, %s\n", validate_trace ? "matched" : "recorded",
                    sim_path.c_str(), local_path.c_str());
    }
    print_replay_probe(tree);
    return 0;
}

}  // namespace pocket

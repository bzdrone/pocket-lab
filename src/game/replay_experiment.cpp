#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>

#include "engine/scene_tree.h"
#include "engine/trace.h"
#include "features/vehicle_combat.h"
#include "game/common.h"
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

}  // namespace

int run_sdl3_replay(SceneTree& tree, const std::string& path, bool recording,
                    const std::string& trace_prefix, bool validate_trace) {
    if (Match* match = find_match(&tree)) match->auto_reload = false;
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
    run(platform, tree, [](SceneTree& frame) {
        if (frame.get_frame() % 60 == 0) print_replay_probe(frame);
    });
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

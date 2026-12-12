#include <cstdio>
#include <string>

#include "engine/scene_tree.h"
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

}  // namespace

int run_sdl3_replay(SceneTree& tree, const std::string& path, bool recording) {
    if (Match* match = find_match(&tree)) match->auto_reload = false;
    Sdl3Platform platform;
    Sdl3Replay& replay = platform.replay();
    if (!(recording ? replay.open_recording(path) : replay.open_replay(path)) ||
        !platform.init("Pocket Lab", tree.res_root)) {
        if (const char* error = replay.get_error()) std::fprintf(stderr, "%s: %s\n", path.c_str(), error);
        return 1;
    }
    run(platform, tree, [](SceneTree& frame) {
        if (frame.get_frame() % 60 == 0) print_replay_probe(frame);
    });
    if (!replay.finish()) {
        std::fprintf(stderr, "%s: %s\n", path.c_str(), replay.get_error());
        return 1;
    }
    print_replay_probe(tree);
    return 0;
}

}  // namespace pocket

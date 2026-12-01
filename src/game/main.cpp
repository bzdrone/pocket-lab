// Pocket Lab.
//
//   pocket_lab [--scene NAME]
//       open a window (SDL3 builds) on scenes/NAME.scene, next to the
//       executable; "side" by default. NAME may also be a path to a
//       .scene file.
//   pocket_lab --headless [--scene NAME] [--frames N]
//       run without a window, with scripted input (walk right, jump);
//       prints the player's state at the end

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "engine/node2d.h"
#include "engine/platform_headless.h"
#include "engine/scene_file.h"
#include "engine/scene_tree.h"
#include "game/common.h"
#include "game/scenes.h"

#if POCKET_WITH_SDL3
#include "platform/sdl3/platform_sdl3.h"
#endif

using namespace pocket;

namespace {

// A bare name means scenes/NAME.scene beside the executable.
std::string scene_path(const std::string& name, const char* argv0) {
    bool is_path = name.find('/') != std::string::npos ||
                   (name.size() > 6 && name.compare(name.size() - 6, 6, ".scene") == 0);
    if (is_path) return name;
    std::string exe(argv0);
    size_t slash = exe.rfind('/');
    std::string dir = slash == std::string::npos ? "." : exe.substr(0, slash);
    return dir + "/scenes/" + name + ".scene";
}

Node2D* find_player(SceneTree& tree) {
    auto players = tree.get_nodes_in_group("players");
    return players.empty() ? nullptr : players.front()->as_node2d();
}

int run_headless(SceneTree& tree, uint64_t frames) {
    HeadlessPlatform platform(frames);
    platform.script_input(0, "move_right", 1);
    platform.script_input(0, "move_up", 1);
    platform.script_input(30, "jump", 1);
    platform.script_input(31, "jump", 0);
    platform.script_input(90, "move_right", 0);
    platform.script_input(90, "move_up", 0);

    run(platform, tree);

    std::printf("after %llu frames, %llu ticks",
                static_cast<unsigned long long>(tree.get_frame()),
                static_cast<unsigned long long>(tree.get_physics_tick()));
    if (Node2D* player = find_player(tree)) {
        std::printf(": player at (%.2f, %.2f)", static_cast<double>(player->position.x),
                    static_cast<double>(player->position.y));
    }
    std::printf("\n");
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    bool headless = !POCKET_WITH_SDL3;
    uint64_t frames = 120;
    std::string scene_name = "side";
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--headless") == 0) {
            headless = true;
        } else if (std::strcmp(argv[i], "--frames") == 0 && i + 1 < argc) {
            frames = std::strtoull(argv[++i], nullptr, 10);
        } else if (std::strcmp(argv[i], "--scene") == 0 && i + 1 < argc) {
            scene_name = argv[++i];
        } else {
            std::fprintf(stderr, "usage: %s [--scene NAME|PATH] [--headless [--frames N]]\n", argv[0]);
            return 2;
        }
    }

    NodeRegistry registry;
    register_game_types(registry);
    SceneError error;
    auto scene = load_scene_file(scene_path(scene_name, argv[0]), registry, &error);
    if (!scene) {
        std::fprintf(stderr, "%s\n", error.to_string().c_str());
        return 2;
    }
    SceneTree tree;
    tree.get_root()->add_child<DebugToggles>();
    tree.get_root()->add_child(std::move(scene));

    if (headless) return run_headless(tree, frames);

#if POCKET_WITH_SDL3
    Sdl3Platform platform;
    if (!platform.init("Pocket Lab")) return 1;
    run(platform, tree);
#endif
    return 0;
}

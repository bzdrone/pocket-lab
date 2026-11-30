// Pocket Lab.
//
//   pocket_lab                     open a window (SDL3 builds)
//   pocket_lab --headless [--frames N]
//                                  run without a window, with scripted
//                                  input; prints signals and final state

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "engine/platform_headless.h"
#include "engine/scene_tree.h"
#include "game/player.h"
#include "game/spike_nodes.h"

#if POCKET_WITH_SDL3
#include "platform/sdl3/platform_sdl3.h"
#endif

using namespace pocket;

namespace {

class Main : public Node {
public:
    explicit Main(bool verbose) : Node("Main"), verbose_(verbose) {}

protected:
    void _ready() override {
        add_child<Floor>();
        add_child<TouchControls>();  // before Player: sets actions first
        add_child<PenTrail>();
        auto* player = add_child<Player>();
        add_child<InputReadout>();
        player->jumped.connect([this] { log("jumped"); });
        player->landed.connect([this] { log("landed"); });
    }

private:
    void log(const char* what) {
        if (!verbose_) return;
        std::printf("tick %llu: %s\n",
                    static_cast<unsigned long long>(get_tree()->get_physics_tick()), what);
    }
    bool verbose_;
};

int run_headless(uint64_t frames) {
    SceneTree tree;
    tree.get_root()->add_child<Main>(true);

    HeadlessPlatform platform(frames);
    platform.script_input(0, "move_right", 1);
    platform.script_input(30, "jump", 1);
    platform.script_input(31, "jump", 0);
    platform.script_input(60, "move_right", 0);

    run(platform, tree);

    auto* player = static_cast<Player*>(tree.get_root()->get_node("Main/Player"));
    std::printf("after %llu frames, %llu ticks: player at (%.2f, %.2f), %s\n",
                static_cast<unsigned long long>(tree.get_frame()),
                static_cast<unsigned long long>(tree.get_physics_tick()),
                static_cast<double>(player->position.x), static_cast<double>(player->position.y),
                player->on_floor ? "on floor" : "in air");
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    bool headless = !POCKET_WITH_SDL3;
    uint64_t frames = 120;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--headless") == 0) {
            headless = true;
        } else if (std::strcmp(argv[i], "--frames") == 0 && i + 1 < argc) {
            frames = std::strtoull(argv[++i], nullptr, 10);
        } else {
            std::fprintf(stderr, "usage: %s [--headless [--frames N]]\n", argv[0]);
            return 2;
        }
    }
    if (headless) return run_headless(frames);

#if POCKET_WITH_SDL3
    Sdl3Platform platform;
    if (!platform.init("Pocket Lab")) return 1;
    SceneTree tree;
    tree.get_root()->add_child<Main>(true);
    run(platform, tree);
#endif
    return 0;
}

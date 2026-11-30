// Pocket Lab: for now, a headless run of the placeholder scene with
// scripted input. Prints each signal with its physics tick and the
// player's final state.
//
//   pocket_lab [--frames N]

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "engine/platform_headless.h"
#include "engine/scene_tree.h"
#include "game/player.h"

using namespace pocket;

namespace {

class Main : public Node {
public:
    Main() : Node("Main") {}

protected:
    void _ready() override {
        auto* player = add_child<Player>();
        player->jumped.connect([this] { log("jumped"); });
        player->landed.connect([this] { log("landed"); });
    }

private:
    void log(const char* what) {
        std::printf("tick %llu: %s\n",
                    static_cast<unsigned long long>(get_tree()->get_physics_tick()), what);
    }
};

}  // namespace

int main(int argc, char** argv) {
    uint64_t frames = 120;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--frames") == 0 && i + 1 < argc) {
            frames = std::strtoull(argv[++i], nullptr, 10);
        } else {
            std::fprintf(stderr, "usage: %s [--frames N]\n", argv[0]);
            return 2;
        }
    }

    SceneTree tree;
    tree.get_root()->add_child<Main>();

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

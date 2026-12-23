#include "platform/web/web_loop.h"

#include <cstdlib>

#include <emscripten.h>

#include "engine/platform.h"

// Tells the page the first frame is drawn.
EM_JS(void, notify_started, (), {
    if (Module.onGameStarted) Module.onGameStarted();
})

namespace pocket {
namespace {

struct Game {
    Platform* platform;
    SceneTree* tree;
    bool started = false;
};

void frame(void* arg) {
    auto* game = static_cast<Game*>(arg);
    if (!run_frame(*game->platform, *game->tree)) {
        emscripten_cancel_main_loop();
    } else if (!game->started) {
        game->started = true;
        notify_started();
    }
}

}  // namespace

void run_in_browser(Platform& platform, SceneTree& tree) {
    static Game game;
    game = {&platform, &tree};
    emscripten_set_main_loop_arg(frame, &game, 0, true);
    std::abort();  // not reached
}

}  // namespace pocket

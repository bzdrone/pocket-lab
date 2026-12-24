#include "platform/web/web_loop.h"

#include <cstdlib>
#include <string>

#include <emscripten.h>
#include <unistd.h>

#include "engine/platform.h"
#include "engine/scene_tree.h"

// Tells the page the first frame is drawn.
EM_JS(void, notify_started, (), {
    if (Module.onGameStarted) Module.onGameStarted();
})

// See banks.js.
EM_JS(int, prepare_banks, (const char* scene), { return Module.banks.prepare(UTF8ToString(scene)) ? 1 : 0; })
EM_JS(int, missing_music, (), { return Module.banks.missingMusic(); })

namespace pocket {
namespace {

bool is_scene_ready(std::string_view path) {
    static std::string ready;  // asked every frame, so remember the answer
    if (path == ready) return true;
    const std::string scene(path);
    if (!prepare_banks(scene.c_str())) return false;
    ready = scene;
    return true;
}

SoundFile get_sound_file(std::string_view path) {
    if (path.starts_with("res://") && access(("/" + std::string(path.substr(6))).c_str(), R_OK) == 0) {
        return SoundFile::Ready;
    }
    switch (missing_music()) {
        case 1: return SoundFile::Loading;
        case 2: return SoundFile::Failed;
        default: return SoundFile::Ready;  // opening it reports the error
    }
}

struct Game {
    Platform* platform;
    SceneTree* tree;
    bool started = false;
};

void frame(void* arg) {
    auto* game = static_cast<Game*>(arg);
    if (!run_frame(*game->platform, *game->tree)) {
        emscripten_cancel_main_loop();
    } else if (!game->started && game->tree->get_frame() > 0) {
        game->started = true;
        notify_started();
    }
}

}  // namespace

void run_in_browser(Platform& platform, SceneTree& tree) {
    static Game game;
    game = {&platform, &tree};
    tree.is_scene_ready = is_scene_ready;
    tree.audio().file_state = get_sound_file;
    emscripten_set_main_loop_arg(frame, &game, 0, true);
    std::abort();  // not reached
}

}  // namespace pocket

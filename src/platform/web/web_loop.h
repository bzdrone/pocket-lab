#pragma once

namespace pocket {

class Platform;
class SceneTree;

// Hands the frames to the browser, which calls for one per screen refresh.
// Never returns: the browser needs the main thread back, so Emscripten
// leaves main() here and keeps its variables alive.
[[noreturn]] void run_in_browser(Platform& platform, SceneTree& tree);

}  // namespace pocket

#include "engine/platform.h"

#include "engine/scene_tree.h"

namespace pocket {

bool run_frame(Platform& platform, SceneTree& tree) {
    double elapsed = 0;
    if (tree.is_quitting() || tree.has_trace_error()) return false;
    // Before the platform reads the clock or any input: a recording must not
    // depend on how long a download took.
    if (!tree.finish_scene_change()) return true;
    if (!platform.begin_frame(tree.input(), elapsed)) return false;
    tree.advance(elapsed);
    if (tree.has_trace_error()) return false;
    platform.end_frame(tree);
    return true;
}

void run(Platform& platform, SceneTree& tree, void (*after_frame)(SceneTree&)) {
    while (run_frame(platform, tree)) {
        if (after_frame) after_frame(tree);
    }
}

}  // namespace pocket

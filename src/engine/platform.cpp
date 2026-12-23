#include "engine/platform.h"

#include "engine/scene_tree.h"

namespace pocket {

bool run_frame(Platform& platform, SceneTree& tree) {
    double elapsed = 0;
    if (tree.is_quitting() || tree.has_trace_error() || !platform.begin_frame(tree.input(), elapsed)) return false;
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

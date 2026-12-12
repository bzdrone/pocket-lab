#include "engine/platform.h"

#include "engine/scene_tree.h"

namespace pocket {

void run(Platform& platform, SceneTree& tree, void (*after_frame)(SceneTree&)) {
    double elapsed = 0;
    while (!tree.is_quitting() && !tree.has_trace_error() && platform.begin_frame(tree.input(), elapsed)) {
        tree.advance(elapsed);
        if (tree.has_trace_error()) break;
        platform.end_frame(tree);
        if (after_frame) after_frame(tree);
    }
}

}  // namespace pocket

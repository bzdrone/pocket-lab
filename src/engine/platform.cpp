#include "engine/platform.h"

#include "engine/scene_tree.h"

namespace pocket {

void run(Platform& platform, SceneTree& tree) {
    double elapsed = 0;
    while (!tree.is_quitting() && platform.begin_frame(tree.input(), elapsed)) {
        tree.advance(elapsed);
        platform.end_frame(tree);
    }
}

}  // namespace pocket

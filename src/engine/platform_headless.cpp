#include "engine/platform_headless.h"

#include "engine/scene_tree.h"

namespace pocket {

HeadlessPlatform::HeadlessPlatform(uint64_t frame_count, double frame_seconds)
    : frame_count_(frame_count), frame_seconds_(frame_seconds) {}

void HeadlessPlatform::script_input(uint64_t frame, std::string action, real_t strength) {
    script_.push_back({frame, std::move(action), strength});
}

bool HeadlessPlatform::begin_frame(Input& input, double& elapsed) {
    if (frame_ >= frame_count_) return false;
    for (const auto& s : script_) {
        if (s.frame == frame_) input.set_action_strength(s.action, s.strength);
    }
    elapsed = frame_seconds_;
    return true;
}

void HeadlessPlatform::end_frame(SceneTree& tree) {
    tree.audio().clear_pending();
    ++frame_;
}

}  // namespace pocket

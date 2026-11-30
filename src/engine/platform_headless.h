#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "engine/platform.h"

namespace pocket {

// A platform with no window. Time advances by a fixed amount per frame
// and input comes from a script, so every run is identical. Used for
// tests, servers, and trace and replay runs.
class HeadlessPlatform : public Platform {
public:
    explicit HeadlessPlatform(uint64_t frame_count, double frame_seconds = 1.0 / 60.0);

    // From frame `frame` on, `action` has `strength` (0 releases it).
    void script_input(uint64_t frame, std::string action, real_t strength);

    bool begin_frame(Input& input, double& elapsed) override;
    void end_frame(SceneTree& tree) override;

private:
    struct ScriptedInput {
        uint64_t frame;
        std::string action;
        real_t strength;
    };
    std::vector<ScriptedInput> script_;
    uint64_t frame_count_;
    uint64_t frame_ = 0;
    double frame_seconds_;
};

}  // namespace pocket

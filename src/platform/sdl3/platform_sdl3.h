#pragma once

#include <cstdint>
#include <memory>

#include "engine/platform.h"

struct SDL_Window;
struct SDL_Renderer;
union SDL_Event;

namespace pocket {

class Sdl3Canvas;

// The SDL3 platform: a window, keyboard, mouse, touch and pen input, and
// 2D drawing through SDL's renderer. The game screen is a fixed
// 360×240, scaled up by whole numbers to fit the window (2× fills the
// RG34XXSP's 720×480 exactly).
class Sdl3Platform : public Platform {
public:
    static constexpr int kScreenWidth = 360;
    static constexpr int kScreenHeight = 240;

    Sdl3Platform();
    ~Sdl3Platform() override;

    // Opens the window. Returns false (and prints why) on failure.
    bool init(const char* title, int window_scale = 2);

    bool begin_frame(Input& input, double& elapsed) override;
    void end_frame(SceneTree& tree) override;

private:
    void handle_event(Input& input, SDL_Event& event);

    SDL_Window* window_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    std::unique_ptr<Sdl3Canvas> canvas_;
    uint64_t last_ticks_ns_ = 0;
    bool quit_requested_ = false;

    // The finger currently driving the pointer, if any (0 = none).
    uint64_t active_finger_ = 0;

    // Event counts, shown on screen while testing input.
    uint32_t pen_events_ = 0;
    uint32_t touch_events_ = 0;
    uint32_t mouse_events_ = 0;
};

}  // namespace pocket

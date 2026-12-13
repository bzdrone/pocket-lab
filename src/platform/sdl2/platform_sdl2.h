#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "engine/audio.h"
#include "engine/platform.h"

struct SDL_Window;
struct SDL_Renderer;
struct _SDL_GameController;
union SDL_Event;

namespace pocket {

class Sdl2Canvas;

// The SDL2 platform, for handhelds whose firmware provides SDL2 with the
// device's video driver (Knulli on the H700 uses a Mali fbdev driver that
// SDL3 lacks). A window, keyboard and gamepad input, and 2D drawing
// through SDL's renderer. No pen or touch: the SDL3 platform covers those.
// The game screen is a fixed 720×480, letterboxed to fit the window.
class Sdl2Platform : public Platform {
public:
    static constexpr int kScreenWidth = 720;
    static constexpr int kScreenHeight = 480;

    Sdl2Platform();
    ~Sdl2Platform() override;

    // Opens the window. `res_root` is the folder "res://" paths refer to.
    // Returns false (and prints why) on failure.
    bool init(const char* title, std::string res_root, int window_scale = 1);

    // Saves frame number `frame` (counted from 1) as a BMP, then quits.
    void request_screenshot(std::string path, uint64_t frame) {
        screenshot_path_ = std::move(path);
        screenshot_frame_ = frame;
    }

    bool begin_frame(Input& input, double& elapsed) override;
    void end_frame(SceneTree& tree) override;

private:
    void handle_event(Input& input, const SDL_Event& event);
    void sync_actions(Input& input);
    int load_clip(std::string_view path);
    void play_sound(std::string_view path, real_t gain);
    void apply_music(const MusicCommand& cmd);

    std::string res_root_;
    SDL_Window* window_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    std::unique_ptr<Sdl2Canvas> canvas_;
    SoundMixer mixer_;
    uint32_t audio_device_ = 0;
    uint64_t last_ticks_ = 0;
    uint64_t ticks_per_second_ = 1;
    bool quit_requested_ = false;
    uint64_t frames_drawn_ = 0;
    std::string screenshot_path_;
    uint64_t screenshot_frame_ = 0;

    std::vector<_SDL_GameController*> controllers_;
    int32_t active_gamepad_id_ = -1;
    bool startup_events_processed_ = false;
    std::vector<uint8_t> key_down_;
    std::vector<real_t> prev_action_strength_;
};

}  // namespace pocket

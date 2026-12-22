#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "engine/audio.h"
#include "engine/platform.h"
#include "platform/sdl3/replay_sdl3.h"
#include "platform/window_tile.h"

struct SDL_Window;
struct SDL_Renderer;
struct SDL_Gamepad;
struct SDL_AudioStream;
union SDL_Event;

namespace pocket {

class Sdl3Canvas;

// The SDL3 platform: a window, keyboard, gamepad, mouse, touch and pen
// input, and 2D drawing through SDL's renderer. The game screen is a fixed 720×480,
// the RG34XXSP's native resolution, letterboxed to fit the window.
class Sdl3Platform : public Platform {
public:
    static constexpr int kScreenWidth = 720;
    static constexpr int kScreenHeight = 480;

    Sdl3Platform();
    ~Sdl3Platform() override;

    // Opens the window. `res_root` is the folder "res://" paths refer to
    // (where the game's scenes and assets are). Returns false (and prints
    // why) on failure. A `tile` places the window to share the display
    // with others, smaller if it must be, and adds its number to the title.
    bool init(const char* title, std::string res_root, int window_scale = 1, WindowTile tile = {});

    // Saves frame number `frame` (counted from 1) to a PNG, then quits.
    // For checking what the game draws without watching it.
    void request_screenshot(std::string path, uint64_t frame) {
        screenshot_path_ = std::move(path);
        screenshot_frame_ = frame;
    }

    Sdl3Replay& replay() { return replay_; }
    bool start_capture(const std::string& path, double remainder, uint8_t scene = 0);
    bool open_playback(const std::string& path);
    bool viewing = false;
    bool finish_capture();
    bool begin_frame(Input& input, double& elapsed) override;
    void end_frame(SceneTree& tree) override;

private:
    void handle_event(Input& input, SDL_Event& event);
    void tile_window(WindowTile tile, int window_scale);
    void update_window(const Input& input);
    void sync_actions(Input& input);
    int load_clip(std::string_view path);
    void play_sound(std::string_view path, real_t gain);
    void apply_music(const MusicCommand& cmd);

    bool initialized_ = false;
    Sdl3Replay replay_;
    bool start_controls_ = true;
    double remainder_ = 0;
    std::string res_root_;
    SDL_Window* window_ = nullptr;
    std::string title_;
    std::string title_suffix_;
    bool is_tiled_ = false;
    bool heard_ = true;
    SDL_Renderer* renderer_ = nullptr;
    std::unique_ptr<Sdl3Canvas> canvas_;
    SoundMixer mixer_;
    SDL_AudioStream* audio_stream_ = nullptr;
    uint64_t last_ticks_ns_ = 0;
    bool quit_requested_ = false;
    uint64_t frames_drawn_ = 0;
    std::string screenshot_path_;
    uint64_t screenshot_frame_ = 0;

    // The finger currently driving the pointer, if any (0 = none).
    uint64_t active_finger_ = 0;

    std::vector<SDL_Gamepad*> gamepads_;
    uint32_t active_gamepad_id_ = 0;
    bool startup_events_processed_ = false;
    std::vector<uint8_t> key_down_;
    std::vector<real_t> prev_action_strength_;
};

}  // namespace pocket

#pragma once

#include <fstream>
#include <string>

#include <SDL3/SDL.h>
#include "engine/input.h"

namespace pocket {

// Hand-written wrappers for the local SDL3 replay experiment.
// The stream is positional and scoped to the same build and machine.
class Sdl3Replay {
public:
    explicit Sdl3Replay(decltype(&::SDL_GetTicksNS) clock = ::SDL_GetTicksNS,
                        decltype(&::SDL_PollEvent) poll = ::SDL_PollEvent)
        : clock_(clock), poll_(poll) {}

    static constexpr size_t history_bytes = 100 * 1024 * 1024;
    bool open_recording(const std::string& path);
    bool open_automatic(const std::string& path, Uint64 previous_clock, Uint8 scene = 0);
    Uint32 seconds = 0;
    Uint8 visited = 0;
    Uint8 scene() const { return scene_; }
    bool sync_view(Input& input, uint8_t& online);
    bool automatic() const { return automatic_; }
    static bool managed_file(const std::string& path);
    bool open_replay(const std::string& path);
    bool finish();
    bool playing() const { return mode_ == Mode::Replay; }
    bool has_controls() const { return is_active() && version_ >= 2; }
    // Capture the logical pad after SDL has resolved device changes and mappings.
    bool sync_pad(Input& input);
    bool sync_start(Input& input, std::vector<uint8_t>& keys, double& remainder);
    bool uses_event(Uint32 type) const;
    static bool pad_event(Uint32 type);
    bool is_active() const { return mode_ != Mode::Live; }
    const char* get_error() const { return error_; }

    Uint64 SDL_GetTicksNS();
    bool SDL_PollEvent(SDL_Event* event, bool (*bound)(SDL_Scancode) = nullptr);

private:
    enum class Mode { Live, Record, Replay };

    bool read_bytes(void* data, size_t size);
    bool write_bytes(const void* data, size_t size);
    bool fail(const char* error);

    decltype(&::SDL_GetTicksNS) clock_;
    decltype(&::SDL_PollEvent) poll_;
    size_t written_ = 0;
    bool automatic_ = false;
    Uint8 scene_ = 0;
    int version_ = 2;
    Mode mode_ = Mode::Live;
    std::fstream stream_;
    const char* error_ = nullptr;
};

}  // namespace pocket

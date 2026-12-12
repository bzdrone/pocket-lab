#pragma once

#include <fstream>
#include <string>

#include <SDL3/SDL.h>

namespace pocket {

// Hand-written wrappers for the keyboard-only SDL3 replay experiment.
// The stream is positional and scoped to the same build and machine.
class Sdl3Replay {
public:
    explicit Sdl3Replay(decltype(&::SDL_GetTicksNS) clock = ::SDL_GetTicksNS,
                        decltype(&::SDL_PollEvent) poll = ::SDL_PollEvent)
        : clock_(clock), poll_(poll) {}

    bool open_recording(const std::string& path);
    bool open_replay(const std::string& path);
    bool finish();
    bool is_active() const { return mode_ != Mode::Live; }
    const char* get_error() const { return error_; }

    Uint64 SDL_GetTicksNS();
    // For the experiment only the event type and the keyboard fields used
    // by the handler are replayed. The platform ignores other event payloads.
    bool SDL_PollEvent(SDL_Event* event);

private:
    enum class Mode { Live, Record, Replay };

    bool read_bytes(void* data, size_t size);
    bool write_bytes(const void* data, size_t size);
    bool fail(const char* error);

    decltype(&::SDL_GetTicksNS) clock_;
    decltype(&::SDL_PollEvent) poll_;
    Mode mode_ = Mode::Live;
    std::fstream stream_;
    const char* error_ = nullptr;
};

}  // namespace pocket

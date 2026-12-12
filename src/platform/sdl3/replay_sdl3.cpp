#include "platform/sdl3/replay_sdl3.h"

#include <cstring>

namespace pocket {
namespace {

constexpr char kHeader[] = "PLSDL3\x01";
constexpr Uint8 kEnd = 0xfe;

}  // namespace

bool Sdl3Replay::fail(const char* error) {
    if (!error_) error_ = error;
    return false;
}

bool Sdl3Replay::read_bytes(void* data, size_t size) {
    if (error_) return false;
    if (!stream_.read(static_cast<char*>(data), static_cast<std::streamsize>(size))) {
        return fail("could not read the next replay value (truncated recording or I/O error)");
    }
    return true;
}

bool Sdl3Replay::write_bytes(const void* data, size_t size) {
    if (error_) return false;
    if (!stream_.write(static_cast<const char*>(data), static_cast<std::streamsize>(size))) {
        return fail("could not write the replay file");
    }
    return true;
}

bool Sdl3Replay::open_recording(const std::string& path) {
    if (is_active()) return fail("replay stream already opened");
    mode_ = Mode::Record;
    stream_.open(path, std::ios::out | std::ios::binary | std::ios::trunc);
    if (!stream_) return fail("could not open recording for writing");
    return write_bytes(kHeader, sizeof(kHeader) - 1);
}

bool Sdl3Replay::open_replay(const std::string& path) {
    if (is_active()) return fail("replay stream already opened");
    mode_ = Mode::Replay;
    stream_.open(path, std::ios::in | std::ios::binary);
    if (!stream_) return fail("could not open recording for reading");
    char header[sizeof(kHeader) - 1];
    return read_bytes(header, sizeof(header)) &&
           (std::memcmp(header, kHeader, sizeof(header)) == 0 || fail("not an SDL3 replay v1 file"));
}

bool Sdl3Replay::finish() {
    if (error_) return false;
    if (mode_ == Mode::Record) {
        if (!write_bytes(&kEnd, sizeof(kEnd))) return false;
        stream_.close();
        if (!stream_) return fail("could not finish writing the replay file");
    } else if (mode_ == Mode::Replay) {
        Uint8 end = 0;
        if (!read_bytes(&end, sizeof(end))) return false;
        if (end != kEnd || stream_.peek() != std::char_traits<char>::eof() || stream_.bad()) {
            return fail("unexpected data at the end of the recording");
        }
    }
    return true;
}

Uint64 Sdl3Replay::SDL_GetTicksNS() {
    if (error_) return 0;
    Uint64 now = 0;
    if (mode_ == Mode::Replay) {
        read_bytes(&now, sizeof(now));
    } else {
        now = clock_();
        if (mode_ == Mode::Record) write_bytes(&now, sizeof(now));
    }
    return now;
}

bool Sdl3Replay::SDL_PollEvent(SDL_Event* event) {
    if (mode_ == Mode::Live) return poll_(event);
    if (error_) return false;
    if (!event) return fail("SDL replay requires an event output buffer");

    // Type zero represents an empty poll. The type is part of the outcome,
    // not a call tag. Never dump SDL_Event itself (it may contain pointers).
    Uint32 type = 0;
    if (mode_ == Mode::Record) {
        if (poll_(event)) type = event->type;
        if (!write_bytes(&type, sizeof(type))) return false;
        if (type == SDL_EVENT_KEY_DOWN || type == SDL_EVENT_KEY_UP) {
            const auto scancode = static_cast<Uint32>(event->key.scancode);
            const Uint8 flags = (event->key.down ? 1 : 0) | (event->key.repeat ? 2 : 0);
            if (!write_bytes(&scancode, sizeof(scancode)) || !write_bytes(&flags, sizeof(flags))) {
                return false;
            }
        }
    } else {
        if (!read_bytes(&type, sizeof(type)) || type == 0) return false;
        *event = {};
        event->type = type;
        if (type == SDL_EVENT_KEY_DOWN || type == SDL_EVENT_KEY_UP) {
            Uint32 scancode = 0;
            Uint8 flags = 0;
            if (!read_bytes(&scancode, sizeof(scancode)) || !read_bytes(&flags, sizeof(flags))) {
                return false;
            }
            if (scancode >= SDL_SCANCODE_COUNT || flags > 3) return fail("invalid recorded key event");
            event->key.scancode = static_cast<SDL_Scancode>(scancode);
            event->key.down = (flags & 1) != 0;
            event->key.repeat = (flags & 2) != 0;
        }
    }
    return type != 0;
}

}  // namespace pocket

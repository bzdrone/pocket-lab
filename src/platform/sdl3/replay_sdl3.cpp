#include "platform/sdl3/replay_sdl3.h"

#include <cstring>
#include <cmath>

namespace pocket {
namespace {

constexpr char kHeader[] = "PLSDL3\x02";
constexpr char kAuto[] = "PLAUTO\x02";
constexpr char kSession3[] = "PLAUTO\x03";
// Version 4 adds the answers of sockets, files and the online service.
constexpr char kSession[] = "PLAUTO\x04";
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
    if (automatic_ && size > history_bytes - written_) return fail("automatic replay exceeded storage limit");
    written_ += size;
    if (!stream_.write(static_cast<const char*>(data), static_cast<std::streamsize>(size))) {
        return fail("could not write the replay file");
    }
    return true;
}

bool Sdl3Replay::open_recording(const std::string& path) {
    if (is_active()) return fail("replay stream already opened");
    mode_ = Stream::Record;
    if (scene_) version_ = 4;
    stream_.open(path, std::ios::out | std::ios::binary | std::ios::trunc);
    if (!stream_) return fail("could not open recording for writing");
    return write_bytes(scene_ ? kSession : (automatic_ ? kAuto : kHeader), sizeof(kHeader) - 1);
}

bool Sdl3Replay::open_automatic(const std::string& path, Uint64 previous_clock, Uint8 scene) {
    scene_ = scene;
    automatic_ = true;
    return open_recording(path) && (!scene_ || (write_bytes(&scene_, 1) &&
           write_bytes(&seconds, sizeof(seconds)) && write_bytes(&visited, 1))) &&
           write_bytes(&previous_clock, sizeof(previous_clock));
}

bool Sdl3Replay::managed_file(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    char header[sizeof(kAuto) - 1];
    return file.read(header, sizeof(header)) &&
           (!std::memcmp(header, kAuto, sizeof(header)) || !std::memcmp(header, kSession, sizeof(header)) ||
            !std::memcmp(header, kSession3, sizeof(header)));
}

bool Sdl3Replay::open_replay(const std::string& path) {
    if (is_active()) return fail("replay stream already opened");
    mode_ = Stream::Replay;
    stream_.open(path, std::ios::in | std::ios::binary);
    if (!stream_) return fail("could not open recording for reading");
    char header[sizeof(kHeader) - 1];
    if (!read_bytes(header, sizeof(header))) return false;
    if (std::memcmp(header, kAuto, sizeof(header)) == 0) return true;
    const bool v4 = std::memcmp(header, kSession, sizeof(header)) == 0;
    if (v4 || std::memcmp(header, kSession3, sizeof(header)) == 0) {
        version_ = v4 ? 4 : 3;
        return read_bytes(&scene_, 1) && read_bytes(&seconds, sizeof(seconds)) && read_bytes(&visited, 1) &&
               (scene_ != 0 || fail("missing starting scene"));
    }
    version_ = header[sizeof(header) - 1];
    if (std::memcmp(header, kHeader, sizeof(header) - 1) != 0 || (version_ != 1 && version_ != 2))
        return fail("unsupported SDL3 replay header");
    return true;
}

bool Sdl3Replay::pad_event(Uint32 type) {
    return type == SDL_EVENT_GAMEPAD_ADDED || type == SDL_EVENT_GAMEPAD_REMOVED ||
           type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || type == SDL_EVENT_GAMEPAD_BUTTON_UP ||
           type == SDL_EVENT_GAMEPAD_AXIS_MOTION;
}

bool Sdl3Replay::uses_event(Uint32 type) const {
    return !is_active() || type == SDL_EVENT_KEY_DOWN || type == SDL_EVENT_KEY_UP ||
           type == SDL_EVENT_WINDOW_FOCUS_LOST || type == SDL_EVENT_QUIT ||
           (has_controls() && pad_event(type));
}

bool Sdl3Replay::sync_pad(Input& input) {
    auto& pad = input.gamepad();
    Uint8 flags[] = {static_cast<Uint8>(input.active_device()), static_cast<Uint8>(pad.connected)};
    float axes[] = {pad.left_stick.x, pad.left_stick.y, pad.right_stick.x, pad.right_stick.y,
                    pad.left_trigger, pad.right_trigger};
    if (!playing()) {
        return write_bytes(flags, sizeof(flags)) && write_bytes(&pad.buttons, sizeof(pad.buttons)) &&
               write_bytes(axes, sizeof(axes));
    }
    if (!read_bytes(flags, sizeof(flags)) || !read_bytes(&pad.buttons, sizeof(pad.buttons)) ||
        !read_bytes(axes, sizeof(axes))) return false;
    if (flags[0] > static_cast<Uint8>(InputDevice::Pen) || flags[1] > 1 ||
        (pad.buttons >> static_cast<unsigned>(GamepadButton::Count)) != 0)
        return fail("invalid replay controller state");
    for (float value : axes)
        if (!std::isfinite(value) || std::abs(value) > 1) return fail("invalid replay axis");
    if (axes[4] < 0 || axes[5] < 0) return fail("invalid replay trigger");
    input.set_active_device(static_cast<InputDevice>(flags[0]));
    pad.connected = flags[1] != 0;
    pad.left_stick = {axes[0], axes[1]};
    pad.right_stick = {axes[2], axes[3]};
    pad.left_trigger = axes[4];
    pad.right_trigger = axes[5];
    return true;
}

bool Sdl3Replay::sync_start(Input& input, std::vector<uint8_t>& keys, double& remainder) {
    if (!has_controls()) return true;
    if (!sync_pad(input)) return false;
    if (!playing()) return write_bytes(keys.data(), keys.size()) && write_bytes(&remainder, sizeof(remainder));
    if (!read_bytes(keys.data(), keys.size()) || !read_bytes(&remainder, sizeof(remainder))) return false;
    if (!std::isfinite(remainder) || remainder < 0 || remainder >= 1) return fail("invalid starting time");
    return true;
}

// V3 records logical pointer coordinates after SDL conversion. No raw
// device identifiers or text events. The online flags serve version 3
// playback; version 4 also carries every outside source's answers
// (engine/recording.h).
bool Sdl3Replay::sync_view(Input& input, uint8_t& online) {
    if (!scene_) return true;
    auto& p = input.pointer();
    Uint8 flags[] = {online, static_cast<Uint8>(input.active_device()), static_cast<Uint8>(p.kind),
                     static_cast<Uint8>((p.down ? 1 : 0) | (p.eraser ? 2 : 0))};
    float values[] = {p.position.x, p.position.y, p.pressure, p.tilt.x, p.tilt.y};
    if (!playing()) return write_bytes(flags, sizeof(flags)) &&
                           (!flags[2] || write_bytes(values, sizeof(values)));
    if (!read_bytes(flags, sizeof(flags))) return false;
    if (flags[1] > static_cast<Uint8>(InputDevice::Pen) || flags[2] > static_cast<Uint8>(PointerKind::Pen))
        return fail("invalid recorded pointer");
    online = flags[0];
    input.set_active_device(static_cast<InputDevice>(flags[1]));
    p = {};
    if (!flags[2]) return true;
    if (!read_bytes(values, sizeof(values))) return false;
    for (float v : values) if (!std::isfinite(v)) return fail("invalid pointer coordinates");
    p.kind = static_cast<PointerKind>(flags[2]);
    p.down = flags[3] & 1;
    p.eraser = flags[3] & 2;
    p.position = {values[0], values[1]};
    p.pressure = values[2];
    p.tilt = {values[3], values[4]};
    return true;
}

bool Sdl3Replay::finish() {
    if (error_) return false;
    if (mode_ == Stream::Record) {
        if (!write_bytes(&kEnd, sizeof(kEnd))) return false;
        if (scene_) {
            stream_.seekp(sizeof(kSession));  // seven header bytes and the starting scene
            if (!write_bytes(&seconds, sizeof(seconds)) || !write_bytes(&visited, 1)) return false;
        }
        stream_.close();
        if (!stream_) return fail("could not finish writing the replay file");
    } else if (mode_ == Stream::Replay) {
        Uint8 end = 0;
        if (!read_bytes(&end, sizeof(end))) return false;
        if (end != kEnd || stream_.peek() != std::char_traits<char>::eof() || stream_.bad()) {
            return fail("unexpected data at the end of the recording");
        }
    }
    return true;
}

Uint64 Sdl3Replay::SDL_GetTicksNS() {
    if (error_) return automatic_ ? clock_() : 0;
    Uint64 now = 0;
    if (mode_ == Stream::Replay) {
        read_bytes(&now, sizeof(now));
    } else {
        now = clock_();
        if (mode_ == Stream::Record) write_bytes(&now, sizeof(now));
    }
    return now;
}

bool Sdl3Replay::SDL_PollEvent(SDL_Event* event, bool (*bound)(SDL_Scancode)) {
    if (mode_ == Stream::Live || (automatic_ && error_)) return poll_(event);
    if (error_) return false;
    if (!event) return fail("SDL replay requires an event output buffer");

    // Type zero represents an empty poll. The type is part of the outcome,
    // not a call tag. Never dump SDL_Event itself (it may contain pointers).
    Uint32 type = 0;
    if (mode_ == Stream::Record) {
        if (poll_(event)) type = event->type;
        if (!write_bytes(&type, sizeof(type))) return automatic_ && type != 0;
        if (type == SDL_EVENT_KEY_DOWN || type == SDL_EVENT_KEY_UP) {
            // Unbound keys can change the active device but need no identity.
            const auto key = event->key.scancode;
            const auto scancode = static_cast<Uint32>(bound && !bound(key) ? SDL_SCANCODE_UNKNOWN : key);
            const Uint8 flags = (event->key.down ? 1 : 0) | (event->key.repeat ? 2 : 0);
            if (!write_bytes(&scancode, sizeof(scancode)) || !write_bytes(&flags, sizeof(flags))) {
                return automatic_;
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

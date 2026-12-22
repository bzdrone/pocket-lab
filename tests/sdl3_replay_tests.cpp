#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "platform/sdl3/platform_sdl3.h"
#include "platform/sdl3/replay_sdl3.h"
#include "game/replay_history.h"

using pocket::Sdl3Replay;

namespace {

#define CHECK(condition) do { \
    if (!(condition)) { \
        std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        std::exit(1); \
    } \
} while (false)

constexpr Uint64 kTicks[] = {9'000'000'000, 9'016'666'667, 9'416'666'667};
constexpr Uint32 kEventTypes[] = {
    SDL_EVENT_KEY_DOWN, 0, SDL_EVENT_KEY_DOWN, SDL_EVENT_KEY_UP,
    SDL_EVENT_WINDOW_FOCUS_LOST, 0, SDL_EVENT_QUIT, 0,
};
size_t next_clock = 0;
size_t next_poll = 0;

Uint64 SDLCALL fake_clock() {
    CHECK(next_clock < std::size(kTicks));
    return kTicks[next_clock++];
}

bool SDLCALL fake_poll(SDL_Event* event) {
    CHECK(next_poll < std::size(kEventTypes));
    const size_t index = next_poll++;
    const Uint32 type = kEventTypes[index];
    if (!type) return false;
    *event = {};
    event->type = type;
    if (type == SDL_EVENT_KEY_DOWN || type == SDL_EVENT_KEY_UP) {
        event->key.scancode = SDL_SCANCODE_RIGHT;
        event->key.down = type == SDL_EVENT_KEY_DOWN;
        event->key.repeat = index == 2;
    }
    return true;
}

// Both runs exercise the same sequence, including a 400 ms stall and
// separate empty polls between batches that would otherwise be ambiguous.
void check_sequence(Sdl3Replay& replay, bool truncated = false) {
    CHECK(replay.SDL_GetTicksNS() == kTicks[0]);
    SDL_Event event;
    CHECK(replay.SDL_PollEvent(&event) && event.type == SDL_EVENT_KEY_DOWN);
    CHECK(event.key.scancode == SDL_SCANCODE_RIGHT && event.key.down && !event.key.repeat);
    CHECK(!replay.SDL_PollEvent(&event));
    CHECK(replay.SDL_GetTicksNS() == kTicks[1]);
    CHECK(replay.SDL_PollEvent(&event) && event.type == SDL_EVENT_KEY_DOWN);
    CHECK(event.key.scancode == SDL_SCANCODE_RIGHT && event.key.down && event.key.repeat);
    CHECK(replay.SDL_PollEvent(&event) && event.type == SDL_EVENT_KEY_UP);
    CHECK(event.key.scancode == SDL_SCANCODE_RIGHT && !event.key.down && !event.key.repeat);
    CHECK(replay.SDL_PollEvent(&event) && event.type == SDL_EVENT_WINDOW_FOCUS_LOST);
    CHECK(!replay.SDL_PollEvent(&event));
    CHECK(replay.SDL_GetTicksNS() == kTicks[2]);
    CHECK(replay.SDL_PollEvent(&event) && event.type == SDL_EVENT_QUIT);
    CHECK(!replay.SDL_PollEvent(&event));
    CHECK((replay.get_error() != nullptr) == truncated);
}

void test_pad(const std::string& path) {
    using namespace pocket;
    Input in;
    in.set_active_device(InputDevice::Gamepad);
    auto& pad = in.gamepad();
    pad.connected = true;
    pad.set_button(GamepadButton::North, true);
    pad.set_button(GamepadButton::DpadDown, true);
    pad.left_stick = {-0.72f, 0.18f};
    pad.right_stick = {0.1f, -0.7f};
    pad.left_trigger = 0.25f;
    pad.right_trigger = 0.75f;
    double remainder = 0.012;
    std::vector<uint8_t> keys(SDL_SCANCODE_COUNT);
    keys[SDL_SCANCODE_UP] = 1;
    {
        Sdl3Replay record;
        CHECK(record.open_automatic(path, 123));
        CHECK(record.sync_start(in, keys, remainder));
        pad.set_button(GamepadButton::North, false);
        CHECK(record.sync_pad(in));
        in.gamepad() = {};
        in.set_active_device(InputDevice::KeyboardMouse);
        CHECK(record.sync_pad(in));
        CHECK(record.finish());
    }
    Sdl3Replay replay(fake_clock, fake_poll);
    CHECK(replay.open_replay(path));
    CHECK(replay.SDL_GetTicksNS() == 123);
    remainder = 0;
    keys[SDL_SCANCODE_UP] = 0;
    CHECK(replay.sync_start(in, keys, remainder));
    CHECK(remainder == 0.012 && keys[SDL_SCANCODE_UP]);
    CHECK(in.active_device() == InputDevice::Gamepad && pad.connected);
    CHECK(pad.is_pressed(GamepadButton::North) && pad.is_pressed(GamepadButton::DpadDown));
    CHECK(pad.left_stick.x == -0.72f && pad.left_stick.y == 0.18f);
    CHECK(pad.right_stick.x == 0.1f && pad.right_stick.y == -0.7f);
    CHECK(pad.left_trigger == 0.25f && pad.right_trigger == 0.75f);
    CHECK(replay.sync_pad(in) && !pad.is_pressed(GamepadButton::North));
    CHECK(replay.sync_pad(in) && !pad.connected && !pad.buttons);
    CHECK(in.active_device() == InputDevice::KeyboardMouse);
    CHECK(replay.finish());
}

void test_session(const std::string& path) {
    using namespace pocket;
    Input input;
    input.pointer().kind = PointerKind::Touch;
    input.pointer().position = {199, 275};
    input.pointer().down = true;
    input.set_active_device(InputDevice::Touch);
    uint8_t flags = 3;
    {
        Sdl3Replay record;
        CHECK(record.open_automatic(path, 9876, 1));
        CHECK(record.sync_view(input, flags));
        input.pointer() = {};
        flags = 0;
        CHECK(record.sync_view(input, flags));
        record.visited = 131;
        record.seconds = 75;
        CHECK(record.finish());
    }
    Sdl3Replay reader(fake_clock, fake_poll);
    CHECK(reader.open_replay(path) && reader.scene() == 1 && reader.visited == 131 && reader.seconds == 75);
    CHECK(reader.SDL_GetTicksNS() == 9876);
    Input restored;
    CHECK(reader.sync_view(restored, flags) && flags == 3);
    CHECK(restored.pointer().down && restored.pointer().position.x == 199 && restored.pointer().position.y == 275);
    CHECK(restored.active_device() == InputDevice::Touch);
    CHECK(reader.sync_view(restored, flags) && flags == 0 && !restored.pointer().down);
    CHECK(reader.finish());
}

// A key takes a bot's controls over; losing the keyboard gives them back.
void test_takeover() {
    using namespace pocket;
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
    SDL_SetHint(SDL_HINT_RENDER_DRIVER, "software");
    Sdl3Platform platform;
    CHECK(platform.init("takeover", "."));
    Input in;
    double elapsed = 0;
    const auto send = [&](Uint32 type, SDL_Scancode key = SDL_SCANCODE_UNKNOWN) {
        SDL_Event event{};
        event.type = type;
        if (key != SDL_SCANCODE_UNKNOWN) {
            event.key.scancode = key;
            event.key.down = type == SDL_EVENT_KEY_DOWN;
        }
        CHECK(SDL_PushEvent(&event));
        CHECK(platform.begin_frame(in, elapsed));
    };
    in.set_autopilot_strength("accelerate", 1);
    send(SDL_EVENT_WINDOW_FOCUS_GAINED);
    send(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_F1);
    CHECK(!in.is_player_in_control() && in.is_action_pressed("accelerate"));
    send(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_A);
    CHECK(in.is_player_in_control() && in.is_action_pressed("move_left") && !in.is_action_pressed("accelerate"));
    send(SDL_EVENT_WINDOW_FOCUS_LOST);
    CHECK(!in.is_player_in_control() && !in.is_action_pressed("move_left") && in.is_action_pressed("accelerate"));
    // Coming back isn't enough; a key is.
    send(SDL_EVENT_WINDOW_FOCUS_GAINED);
    CHECK(!in.is_player_in_control());
    send(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_A);
    CHECK(in.is_player_in_control());
}

void test_history(const std::string& base) {
    namespace fs = std::filesystem;
    const fs::path folder = base + ".history-" + std::to_string(fs::file_time_type::clock::now().time_since_epoch().count());
    CHECK(fs::create_directory(folder));
    const auto now = fs::file_time_type::clock::now();
    auto automatic = [&](const char* name, int age) {
        const auto file = folder / name;
        Sdl3Replay record;
        CHECK(record.open_automatic(file.string(), 111, file.filename().string().starts_with("session-") ? 1 : 0) && record.finish());
        fs::last_write_time(file, now - std::chrono::hours(age));
        return file;
    };
    const auto old = automatic("wheels-up-100.replay", 3);
    const auto mid = automatic("wheels-up-200.replay", 2);
    const auto recent = automatic("session-300.replay", 1);
    const auto renamed = automatic("favourite.replay", 5);
    const auto stale = automatic("wheels-up-101.part", 48);
    const auto writing = automatic("wheels-up-301.part", 0);
    const auto manual = folder / "wheels-up-123.replay";
    Sdl3Replay record;
    CHECK(record.open_recording(manual.string()) && record.finish());
    const auto trace = folder / "wheels-up-123.sim.trace";
    std::ofstream(trace) << "test";
    pocket::trim_replay_history(folder, 2);
    CHECK(!fs::exists(old) && fs::exists(mid) && fs::exists(recent));
    CHECK(!fs::exists(stale) && fs::exists(writing));
    pocket::trim_replay_history(folder, 20, fs::file_size(recent));
    CHECK(!fs::exists(mid) && fs::exists(recent));
    for (auto file : {recent, writing, manual, trace, renamed}) CHECK(fs::remove(file));
    CHECK(fs::remove(folder));
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 2);
    {
        Sdl3Replay recorder(fake_clock, fake_poll);
        CHECK(recorder.open_recording(argv[1]));
        check_sequence(recorder);
        CHECK(recorder.finish());
    }
    CHECK(next_clock == std::size(kTicks) && next_poll == std::size(kEventTypes));
    {
        Sdl3Replay replay(fake_clock, fake_poll);  // Any live call now fails the test.
        CHECK(replay.open_replay(argv[1]));
        check_sequence(replay);
        CHECK(replay.finish());
    }
    {
        std::ofstream extra(argv[1], std::ios::binary | std::ios::app);
        extra.put('x');
        CHECK(extra.good());
    }
    {
        Sdl3Replay replay(fake_clock, fake_poll);
        CHECK(replay.open_replay(argv[1]));
        check_sequence(replay);
        CHECK(!replay.finish() && replay.get_error());
    }
    std::error_code ec;
    const auto size = std::filesystem::file_size(argv[1], ec);
    CHECK(!ec && size > 6);
    // Remove the last empty poll, the footer and the extra byte.
    std::filesystem::resize_file(argv[1], size - 6, ec);
    CHECK(!ec);
    {
        Sdl3Replay replay(fake_clock, fake_poll);
        CHECK(replay.open_replay(argv[1]));
        check_sequence(replay, true);
        CHECK(!replay.finish() && replay.get_error());
    }
    // Legacy recordings include only the type of gamepad events.
    {
        std::ofstream legacy(argv[1], std::ios::binary);
        legacy.write("PLSDL3\x01", 7);
        const Uint32 added = SDL_EVENT_GAMEPAD_ADDED;
        legacy.write(reinterpret_cast<const char*>(&added), sizeof(added));
        legacy.put(static_cast<char>(0xfe));
    }
    {
        Sdl3Replay replay(fake_clock, fake_poll);
        CHECK(replay.open_replay(argv[1]));
        SDL_Event event{};
        CHECK(replay.SDL_PollEvent(&event) && !replay.uses_event(event.type));
        CHECK(replay.finish());
    }
    test_pad(argv[1]);
    test_session(argv[1]);
    test_history(argv[1]);
    test_takeover();
    CHECK(std::remove(argv[1]) == 0);
    return 0;
}

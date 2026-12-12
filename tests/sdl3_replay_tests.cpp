#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "platform/sdl3/replay_sdl3.h"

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
    CHECK(std::remove(argv[1]) == 0);
    return 0;
}

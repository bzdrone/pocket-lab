#include "platform/debug/frame_watchdog.h"

#include <chrono>
#include <cstdint>
#include <cstdio>

#include "engine/frame_beat.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <pthread.h>
#include <signal.h>

#include <fstream>
#include <string>
#endif

namespace pocket {
namespace {

constexpr int kStepMs = 100;

#ifndef _WIN32
pthread_t main_thread;

bool debugger_attached() {
    std::ifstream status("/proc/self/status");
    std::string line;
    while (std::getline(status, line)) {
        if (line.rfind("TracerPid:", 0) == 0) return std::stoi(line.substr(10)) != 0;
    }
    return false;
}
#endif

void stop_in_debugger(uint64_t frame, double seconds) {
#ifdef _WIN32
    if (!IsDebuggerPresent()) {
        std::fprintf(stderr, "watchdog: frame %llu has run over %.1f s\n", static_cast<unsigned long long>(frame),
                     seconds);
        return;
    }
    std::fprintf(stderr, "watchdog: frame %llu ran over %.1f s; `thread 1` then `bt` shows it\n",
                 static_cast<unsigned long long>(frame), seconds);
    DebugBreak();
#else
    if (!debugger_attached()) {
        std::fprintf(stderr, "watchdog: frame %llu has run over %.1f s\n", static_cast<unsigned long long>(frame),
                     seconds);
        return;
    }
    std::fprintf(stderr, "watchdog: frame %llu ran over %.1f s; stopping the main thread\n",
                 static_cast<unsigned long long>(frame), seconds);
    pthread_kill(main_thread, SIGTRAP);
#endif
}

}  // namespace

FrameWatchdog::FrameWatchdog(double seconds) {
    if (seconds <= 0) return;
#ifndef _WIN32
    main_thread = pthread_self();
#endif
    const int steps = static_cast<int>(seconds * 1000 / kStepMs + 0.5);
    thread_ = std::thread([this, steps] { watch(steps < 1 ? 1 : steps); });
}

FrameWatchdog::~FrameWatchdog() {
    stop_ = true;
    if (thread_.joinable()) thread_.join();
}

void FrameWatchdog::watch(int limit_steps) {
    uint64_t seen = get_frame_beats();
    int stalled = 0;
    bool reported = false;
    while (!stop_) {
        std::this_thread::sleep_for(std::chrono::milliseconds(kStepMs));
        const uint64_t now = get_frame_beats();
        if (now != seen || now == 0) {  // a new frame, or none yet (loading)
            seen = now;
            stalled = 0;
            reported = false;
            continue;
        }
        if (++stalled >= limit_steps && !reported) {
            reported = true;  // once per slow frame
            stop_in_debugger(now, limit_steps * kStepMs / 1000.0);
        }
    }
}

}  // namespace pocket

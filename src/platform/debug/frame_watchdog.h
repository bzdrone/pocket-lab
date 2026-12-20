#pragma once

#include <atomic>
#include <thread>

namespace pocket {

// Watches the frame beat from a thread of its own. When one frame takes
// longer than `seconds` of the watchdog's own running time, it stops the
// process in the debugger if one is attached (on Linux in the main thread,
// on Windows in the watchdog's thread: `thread 1` then `bt` shows the
// frame), and otherwise prints a warning. Time spent stopped in the
// debugger never counts, since the watchdog is stopped too. Make it on the
// main thread.
class FrameWatchdog {
public:
    explicit FrameWatchdog(double seconds);
    ~FrameWatchdog();
    FrameWatchdog(const FrameWatchdog&) = delete;
    FrameWatchdog& operator=(const FrameWatchdog&) = delete;

private:
    void watch(int limit_steps);

    std::atomic<bool> stop_{false};
    std::thread thread_;
};

}  // namespace pocket

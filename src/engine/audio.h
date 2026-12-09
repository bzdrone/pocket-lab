#pragma once

#include <cstddef>
#include <deque>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include "engine/math.h"

namespace pocket {

struct SoundPlay {
    std::string path;
    real_t gain = 1.0f;
};

// Per-frame sound request queue on SceneTree. Game/kit code calls play(); the
// platform backend drains pending() at the end of each frame (HeadlessPlatform
// clears it silently).
class Audio {
public:
    void play(std::string_view path, real_t gain = 1.0f);

    const std::vector<SoundPlay>& pending() const { return pending_; }
    std::vector<SoundPlay> take_pending();
    void clear_pending() { pending_.clear(); }

private:
    std::vector<SoundPlay> pending_;
};

// Thread-safe mono float voice mixer shared by the SDL2 and SDL3 platforms.
// Clips are added on the main thread (empty samples cache failed loads so
// errors are reported once); mix() is called from the platform audio thread.
class SoundMixer {
public:
    static constexpr int kSampleRate = 44100;
    static constexpr int kMaxVoices = 24;

    int find_clip(std::string_view path) const;
    int add_clip(std::string path, std::vector<float> samples);

    void trigger(int clip_index, float gain);
    void mix(float* out, size_t frames);

private:
    struct Clip {
        std::string path;
        std::vector<float> samples;
    };
    struct Voice {
        bool active = false;
        int clip = -1;
        size_t cursor = 0;
        float gain = 1.0f;
    };

    mutable std::mutex mutex_;
    std::deque<Clip> clips_;
    Voice voices_[kMaxVoices]{};
};

}  // namespace pocket

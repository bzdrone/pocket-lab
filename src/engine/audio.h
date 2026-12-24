#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "engine/math.h"

namespace pocket {

struct SoundPlay {
    std::string path;
    real_t gain = 1.0f;
};

// Track zero is music. Scenes can use the other tracks for independently looping sounds.
inline constexpr int kAudioTracks = 4;

struct MusicCommand {
    enum class Kind : uint8_t { Play, Stop };
    Kind kind = Kind::Stop;
    std::string path;
    real_t gain = 1.0f;
    bool loop = true;
    int track = 0;
    int fade_ms = 0;
};

// Whether a sound file can be played yet. Only a build that downloads its files
// while it runs has any that are Loading or Failed.
enum class SoundFile { Ready, Loading, Failed };

// Per-frame sound and music request queues on SceneTree. Game/kit code calls
// play(), play_music(), and stop_music(); the platform backend drains them at
// the end of each frame (HeadlessPlatform clears them silently). Nothing tells
// the game whether or when a sound plays, so sound can't change the simulation.
class Audio {
public:
    void play(std::string_view path, real_t gain = 1.0f);
    void play_music(std::string_view path, real_t gain = 0.35f, bool loop = true);
    void stop_music();
    void play_track(int track, std::string_view path, real_t gain, bool loop, int fade_ms);
    void stop_track(int track, int fade_ms);

    const std::vector<SoundPlay>& pending() const { return pending_; }
    std::vector<SoundPlay> take_pending();

    const std::vector<MusicCommand>& pending_music() const { return pending_music_; }
    std::vector<MusicCommand> take_pending_music();

    // Unset, every file is Ready. A looping track whose file is still Loading
    // is silent and starts once the file is there, unless its track was stopped
    // or given something else first. Other late sounds are skipped.
    std::function<SoundFile(std::string_view path)> file_state;

    void clear_pending() {
        pending_.clear();
        pending_music_.clear();
    }

private:
    SoundFile get_file_state(std::string_view path) const { return file_state ? file_state(path) : SoundFile::Ready; }

    std::vector<SoundPlay> pending_;
    std::vector<MusicCommand> pending_music_;
    std::optional<MusicCommand> late_tracks_[kAudioTracks];
};

// Thread-safe mono float mixer shared by the SDL2 and SDL3 platforms: up to
// kMaxVoices overlapping one-shot SFX plus independently replaceable tracks.
// Clips are added on the main thread (empty samples cache failed loads so
// errors are reported once); mix() is called from the platform audio thread.
class SoundMixer {
public:
    static constexpr int kSampleRate = 44100;
    static constexpr int kMaxVoices = 24;

    int find_clip(std::string_view path) const;
    int add_clip(std::string path, std::vector<float> samples);

    void trigger(int clip_index, float gain);
    void play_music(int clip_index, float gain, bool loop);
    void stop_music();
    void play_track(int track, int clip_index, float gain, bool loop, int fade_ms);
    void stop_track(int track, int fade_ms);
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
    struct TrackVoice {
        bool active = false;
        int clip = -1;
        size_t cursor = 0;
        float gain = 0;
        bool loop = true;
        float target = 0;
        int remaining = 0;
    };
    struct Track {
        TrackVoice current;
        TrackVoice outgoing;
    };

    mutable std::mutex mutex_;
    std::deque<Clip> clips_;
    Voice voices_[kMaxVoices]{};
    Track tracks_[kAudioTracks]{};
};

}  // namespace pocket

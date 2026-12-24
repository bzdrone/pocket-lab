#include "engine/audio.h"

#include <algorithm>
#include <cmath>

namespace pocket {

void Audio::play(std::string_view path, real_t gain) {
    if (path.empty() || !std::isfinite(gain) || gain <= 0.0f) return;
    pending_.push_back({std::string(path), std::min(gain, 2.0f)});
}

void Audio::play_music(std::string_view path, real_t gain, bool loop) {
    play_track(0, path, gain, loop, 0);
}

void Audio::stop_music() {
    stop_track(0, 0);
}

void Audio::play_track(int track, std::string_view path, real_t gain, bool loop, int fade_ms) {
    if (track < 0 || track >= kAudioTracks || path.empty() || !std::isfinite(gain) || gain <= 0) return;
    pending_music_.push_back(
        {MusicCommand::Kind::Play, std::string(path), std::min(gain, 2.0f), loop, track, fade_ms});
}

void Audio::stop_track(int track, int fade_ms) {
    if (track < 0 || track >= kAudioTracks) return;
    pending_music_.push_back({MusicCommand::Kind::Stop, {}, 0, false, track, fade_ms});
}

std::vector<SoundPlay> Audio::take_pending() {
    std::vector<SoundPlay> out;
    out.swap(pending_);
    std::erase_if(out, [this](const SoundPlay& s) { return get_file_state(s.path) != SoundFile::Ready; });
    return out;
}

std::vector<MusicCommand> Audio::take_pending_music() {
    std::vector<MusicCommand> out;
    out.swap(pending_music_);
    for (MusicCommand& cmd : out) {
        auto& late = late_tracks_[cmd.track];
        late.reset();
        if (cmd.kind != MusicCommand::Kind::Play) continue;
        const SoundFile state = get_file_state(cmd.path);
        if (state == SoundFile::Ready) continue;
        if (state == SoundFile::Loading && cmd.loop) late = cmd;
        // What the track played before still ends here.
        cmd.kind = MusicCommand::Kind::Stop;
    }
    for (auto& late : late_tracks_) {
        if (!late) continue;
        const SoundFile state = get_file_state(late->path);
        if (state == SoundFile::Loading) continue;
        if (state == SoundFile::Ready) out.push_back(*late);
        late.reset();
    }
    return out;
}

int SoundMixer::find_clip(std::string_view path) const {
    std::lock_guard<std::mutex> lock(mutex_);
    for (size_t i = 0; i < clips_.size(); ++i) {
        if (clips_[i].path == path) return static_cast<int>(i);
    }
    return -1;
}

int SoundMixer::add_clip(std::string path, std::vector<float> samples) {
    std::lock_guard<std::mutex> lock(mutex_);
    for (size_t i = 0; i < clips_.size(); ++i) {
        if (clips_[i].path == path) return static_cast<int>(i);
    }
    clips_.push_back({std::move(path), std::move(samples)});
    return static_cast<int>(clips_.size() - 1);
}

void SoundMixer::trigger(int clip_index, float gain) {
    if (clip_index < 0 || !std::isfinite(gain) || gain <= 0.0f) return;
    std::lock_guard<std::mutex> lock(mutex_);
    if (static_cast<size_t>(clip_index) >= clips_.size()) return;
    if (clips_[static_cast<size_t>(clip_index)].samples.empty()) return;

    int target = -1;
    size_t oldest_cursor = 0;
    for (int i = 0; i < kMaxVoices; ++i) {
        if (!voices_[i].active) {
            target = i;
            break;
        }
        if (target < 0 || voices_[i].cursor > oldest_cursor) {
            target = i;
            oldest_cursor = voices_[i].cursor;
        }
    }
    if (target >= 0) {
        voices_[target] = {true, clip_index, 0, std::min(gain, 2.0f)};
    }
}

void SoundMixer::play_music(int clip_index, float gain, bool loop) {
    play_track(0, clip_index, gain, loop, 0);
}

void SoundMixer::stop_music() {
    stop_track(0, 0);
}

void SoundMixer::stop_track(int track, int fade_ms) {
    play_track(track, -1, 0, false, fade_ms);
}

void SoundMixer::play_track(int track, int clip_index, float gain, bool loop, int fade_ms) {
    if (track < 0 || track >= kAudioTracks) return;
    std::lock_guard<std::mutex> lock(mutex_);
    Track& t = tracks_[track];
    const int fade = std::clamp(fade_ms, 0, 10000) * kSampleRate / 1000;
    if (fade == 0) {
        t.outgoing = {};
    } else if (t.current.active) {
        t.outgoing = t.current;
        t.outgoing.target = 0;
        t.outgoing.remaining = fade;
    }
    t.current = {};
    if (clip_index < 0 || !std::isfinite(gain) || gain <= 0 ||
        static_cast<size_t>(clip_index) >= clips_.size() ||
        clips_[static_cast<size_t>(clip_index)].samples.empty()) return;
    gain = std::min(gain, 2.0f);
    t.current = {true, clip_index, 0, fade ? 0.0f : gain, loop, gain, fade};
}

void SoundMixer::mix(float* out, size_t frames) {
    std::fill_n(out, frames, 0.0f);
    std::lock_guard<std::mutex> lock(mutex_);
    for (Voice& v : voices_) {
        if (!v.active) continue;
        const std::vector<float>& samples = clips_[static_cast<size_t>(v.clip)].samples;
        const size_t avail = v.cursor < samples.size() ? samples.size() - v.cursor : 0;
        const size_t n = std::min(frames, avail);
        for (size_t i = 0; i < n; ++i) {
            out[i] += samples[v.cursor + i] * v.gain;
        }
        v.cursor += n;
        if (v.cursor >= samples.size()) v.active = false;
    }

    const auto mix_track = [&](TrackVoice& v) {
        if (!v.active) return;
        const auto& samples = clips_[static_cast<size_t>(v.clip)].samples;
        for (size_t i = 0; i < frames && v.active; ++i) {
            if (v.remaining > 0) {
                v.gain += (v.target - v.gain) / static_cast<float>(v.remaining);
                if (--v.remaining == 0 && v.target == 0) v.active = false;
            }
            out[i] += samples[v.cursor++] * v.gain;
            if (v.cursor == samples.size()) {
                v.cursor = 0;
                if (!v.loop) v.active = false;
            }
        }
    };
    for (Track& track : tracks_) {
        mix_track(track.outgoing);
        mix_track(track.current);
    }

    for (size_t i = 0; i < frames; ++i) {
        if (std::fabs(out[i]) > 0.9f) out[i] = std::tanh(out[i]);
    }
}

}  // namespace pocket

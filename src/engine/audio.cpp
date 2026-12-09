#include "engine/audio.h"

#include <algorithm>
#include <cmath>

namespace pocket {

void Audio::play(std::string_view path, real_t gain) {
    if (path.empty() || !std::isfinite(gain) || gain <= 0.0f) return;
    pending_.push_back({std::string(path), std::min(gain, 2.0f)});
}

void Audio::play_music(std::string_view path, real_t gain, bool loop) {
    if (path.empty() || !std::isfinite(gain) || gain <= 0.0f) return;
    pending_music_.push_back(
        {MusicCommand::Kind::Play, std::string(path), std::min(gain, 2.0f), loop});
}

void Audio::stop_music() {
    pending_music_.push_back({MusicCommand::Kind::Stop, {}, 0.0f, false});
}

std::vector<SoundPlay> Audio::take_pending() {
    std::vector<SoundPlay> out;
    out.swap(pending_);
    return out;
}

std::vector<MusicCommand> Audio::take_pending_music() {
    std::vector<MusicCommand> out;
    out.swap(pending_music_);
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
    std::lock_guard<std::mutex> lock(mutex_);
    if (clip_index < 0 || !std::isfinite(gain) || gain <= 0.0f ||
        static_cast<size_t>(clip_index) >= clips_.size() ||
        clips_[static_cast<size_t>(clip_index)].samples.empty()) {
        music_.active = false;
        return;
    }
    music_ = {true, clip_index, 0, std::min(gain, 2.0f), loop};
}

void SoundMixer::stop_music() {
    std::lock_guard<std::mutex> lock(mutex_);
    music_.active = false;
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

    if (music_.active) {
        const std::vector<float>& samples = clips_[static_cast<size_t>(music_.clip)].samples;
        if (samples.empty()) {
            music_.active = false;
        } else {
            size_t written = 0;
            while (written < frames && music_.active) {
                if (music_.cursor >= samples.size()) {
                    if (music_.loop) {
                        music_.cursor = 0;
                    } else {
                        music_.active = false;
                        break;
                    }
                }
                const size_t avail = samples.size() - music_.cursor;
                const size_t n = std::min(frames - written, avail);
                for (size_t i = 0; i < n; ++i) {
                    out[written + i] += samples[music_.cursor + i] * music_.gain;
                }
                written += n;
                music_.cursor += n;
                if (music_.cursor >= samples.size()) {
                    if (music_.loop) {
                        music_.cursor = 0;
                    } else {
                        music_.active = false;
                    }
                }
            }
        }
    }

    for (size_t i = 0; i < frames; ++i) {
        if (std::fabs(out[i]) > 0.9f) out[i] = std::tanh(out[i]);
    }
}

}  // namespace pocket

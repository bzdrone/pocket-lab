#include "engine/audio.h"

#include <algorithm>
#include <cmath>

namespace pocket {

void Audio::play(std::string_view path, real_t gain) {
    if (path.empty() || !std::isfinite(gain) || gain <= 0.0f) return;
    pending_.push_back({std::string(path), std::min(gain, 2.0f)});
}

std::vector<SoundPlay> Audio::take_pending() {
    std::vector<SoundPlay> out;
    out.swap(pending_);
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
    for (size_t i = 0; i < frames; ++i) {
        if (std::fabs(out[i]) > 0.9f) out[i] = std::tanh(out[i]);
    }
}

}  // namespace pocket

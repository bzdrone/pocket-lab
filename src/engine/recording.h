#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <type_traits>

#include "engine/online/local_ip.h"
#include "engine/save_data.h"

namespace pocket {

// The outside inputs of a session recording. Each source of nondeterminism
// (sockets, files, the online service) records what the system answered at
// the call that asked, as close to the system as it can, and during
// playback reads the same answer back instead of asking. Code above a
// source cannot tell playback from the live run.
//
// The stream is positional: playback must make the same calls in the same
// order, all on the main thread. A mismatch shows up as a failed stream.
class Recording {
public:
    enum class Mode : uint8_t { Record, Replay };

    virtual ~Recording() = default;
    virtual Mode get_mode() const = 0;
    bool is_replaying() const { return get_mode() == Mode::Replay; }

    // Record: appends the bytes. Replay: reads them into data. False once
    // the stream has failed; it stays failed.
    virtual bool exchange(void* data, size_t size) = 0;
    // Marks the stream failed, for a value that cannot be what was recorded.
    virtual bool fail(const char* error) = 0;
};

// Where sources find the recording in progress. Whoever owns the recording
// sets it with begin() and clears it with end(). A source object (a socket,
// say) made outside the current recording never records into it: playback
// could not have made the same object.
class RecordingSlot {
public:
    void begin(Recording* recording) {
        current_ = recording;
        ++generation_;
    }
    void end() {
        current_ = nullptr;
        ++generation_;
    }
    Recording* get() const { return current_; }
    uint32_t get_generation() const { return generation_; }
    bool is_replaying() const { return current_ && current_->is_replaying(); }

private:
    Recording* current_ = nullptr;
    uint32_t generation_ = 0;
};

// The recording a source object made in `generation` may use, if any.
inline Recording* recording_for(const RecordingSlot* slot, uint32_t generation) {
    return slot && slot->get_generation() == generation ? slot->get() : nullptr;
}

template <class T>
bool record_value(Recording& recording, T& value) {
    static_assert(std::is_trivially_copyable_v<T>);
    return recording.exchange(&value, sizeof(T));
}

// A length and the bytes; playback refuses lengths over max_bytes.
bool record_string(Recording& recording, std::string& text, size_t max_bytes = 16u * 1024u * 1024u);

// Saves and the local clock through the recording. Playback never touches
// the files: reads answer from the recording and writes only report the
// recorded outcome. `files` may be null in playback.
class RecordedSaveData : public SaveData {
public:
    RecordedSaveData(SaveData* files, const RecordingSlot* slot) : files_(files), slot_(slot) {}

    std::string read_text(std::string_view name, size_t max_bytes) const override;
    bool write_text(std::string_view name, std::string_view text) override;
    std::string get_local_date() const override;
    std::string get_local_timestamp() const override;

private:
    bool asks_files() const { return files_ && !(slot_ && slot_->is_replaying()); }
    std::string answer(std::string text) const;

    SaveData* files_;
    const RecordingSlot* slot_;
};

// The local address lookup through the recording.
class RecordedLocalIp : public LocalIpProvider {
public:
    RecordedLocalIp(LocalIpProvider* system, const RecordingSlot* slot) : system_(system), slot_(slot) {}
    std::string detect_local_ipv4(std::string_view service_url) override;

private:
    LocalIpProvider* system_;
    const RecordingSlot* slot_;
};

}  // namespace pocket

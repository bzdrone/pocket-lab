#include "engine/recording.h"

namespace pocket {

bool record_string(Recording& recording, std::string& text, size_t max_bytes) {
    if (!recording.is_replaying() && text.size() > max_bytes) return recording.fail("recorded text too long");
    uint32_t size = static_cast<uint32_t>(text.size());
    if (!record_value(recording, size)) return false;
    if (recording.is_replaying()) {
        if (size > max_bytes) return recording.fail("recorded text too long");
        text.assign(size, '\0');
    }
    return size == 0 || recording.exchange(text.data(), size);
}

std::string RecordedSaveData::answer(std::string text) const {
    if (Recording* recording = slot_ ? slot_->get() : nullptr) {
        if (!record_string(*recording, text) && recording->is_replaying()) return {};
    }
    return text;
}

std::string RecordedSaveData::read_text(std::string_view name, size_t max_bytes) const {
    return answer(asks_files() ? files_->read_text(name, max_bytes) : std::string());
}

bool RecordedSaveData::write_text(std::string_view name, std::string_view text) {
    uint8_t ok = asks_files() && files_->write_text(name, text);
    if (Recording* recording = slot_ ? slot_->get() : nullptr) {
        if (!record_value(*recording, ok)) return false;
    }
    return ok != 0;
}

std::string RecordedSaveData::get_local_date() const {
    return answer(asks_files() ? files_->get_local_date() : std::string());
}

std::string RecordedSaveData::get_local_timestamp() const {
    return answer(asks_files() ? files_->get_local_timestamp() : std::string());
}

std::string RecordedLocalIp::detect_local_ipv4(std::string_view service_url) {
    std::string ip;
    if (system_ && !(slot_ && slot_->is_replaying())) ip = system_->detect_local_ipv4(service_url);
    if (Recording* recording = slot_ ? slot_->get() : nullptr) {
        if (!record_string(*recording, ip, 64) && recording->is_replaying()) return {};
    }
    return ip;
}

}  // namespace pocket

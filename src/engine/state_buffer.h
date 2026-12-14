#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <type_traits>
#include <vector>

namespace pocket {

// Bytes copied out of simulation nodes at a rollback checkpoint and back
// into the same nodes on restore. Reads must mirror writes in order; a
// short or mismatched read clears ok() instead of reading past the end.
class StateBuffer {
public:
    void clear() {
        bytes_.clear();
        rewind();
    }
    void rewind() {
        read_ = 0;
        ok_ = true;
    }
    size_t size() const { return bytes_.size(); }
    // Copy one selected record out of a snapshot before the sender reuses it.
    bool copy_record(size_t offset, size_t length, StateBuffer& record) const {
        if (offset > size() || length > size() - offset || &record == this) return false;
        record.bytes_.assign(bytes_.data() + offset, bytes_.data() + offset + length);
        record.rewind();
        return true;
    }
    bool same_bytes(const StateBuffer& other) const { return bytes_ == other.bytes_; }
    bool ok() const { return ok_; }

    template <class T>
    void put(const T& value) {
        static_assert(std::is_trivially_copyable_v<T>);
        const auto* p = reinterpret_cast<const uint8_t*>(&value);
        bytes_.insert(bytes_.end(), p, p + sizeof(T));
    }

    template <class T>
    void get(T& value) {
        static_assert(std::is_trivially_copyable_v<T>);
        if (!take(sizeof(T))) return;
        std::memcpy(&value, bytes_.data() + read_ - sizeof(T), sizeof(T));
    }

    template <class T>
    void put_vector(const std::vector<T>& values) {
        put(static_cast<uint32_t>(values.size()));
        for (const T& v : values) put(v);
    }

    template <class T>
    void get_vector(std::vector<T>& values) {
        uint32_t count = 0;
        get(count);
        if (!ok_ || count > (bytes_.size() - read_) / sizeof(T)) {
            ok_ = false;
            return;
        }
        values.resize(count);
        for (T& v : values) get(v);
    }

    void put_string(const std::string& text) {
        put(static_cast<uint32_t>(text.size()));
        bytes_.insert(bytes_.end(), text.begin(), text.end());
    }

    void get_string(std::string& text) {
        uint32_t count = 0;
        get(count);
        if (!ok_ || !take(count)) return;
        text.assign(reinterpret_cast<const char*>(bytes_.data() + read_ - count), count);
    }

private:
    bool take(size_t count) {
        if (!ok_ || count > bytes_.size() - read_) {
            ok_ = false;
            return false;
        }
        read_ += count;
        return true;
    }

    std::vector<uint8_t> bytes_;
    size_t read_ = 0;
    bool ok_ = true;
};

}  // namespace pocket

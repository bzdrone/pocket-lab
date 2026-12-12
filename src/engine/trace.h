#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <string>
#include <string_view>

namespace pocket {

// One positional stream of already-computed values. No call substitutes
// a recorded value into the simulation. Context is for diagnostics only.
class Trace {
public:
    virtual ~Trace() = default;
    virtual bool open(const std::string& path) = 0;
    virtual bool finish() = 0;

    void set_context(uint64_t frame, uint64_t tick) { frame_ = frame; tick_ = tick; }
    void value(int32_t v) { append(static_cast<uint32_t>(v)); }
    void value(uint32_t v) { append(v); }
    void value(uint64_t v) { append(v); }
    void value(float v) { append(std::bit_cast<uint32_t>(v)); }
    void value(double v) { append(std::bit_cast<uint64_t>(v)); }
    // Optional breadcrumb. Like a value, this is positional, not a tag
    // attached to every sample or a delimiter for parsing other bytes.
    void mark(uint16_t code) { append(code); }

    bool has_error() const { return !error_.empty(); }
    const std::string& get_error() const { return error_; }

protected:
    bool fail(std::string_view detail);
    virtual bool accept_bytes(const char* data, size_t count) = 0;

private:
    template <class Unsigned>
    void append(Unsigned value) {
        if (has_error()) return;
        uint8_t bytes[sizeof(Unsigned)];
        for (size_t i = 0; i < sizeof(bytes); ++i) {
            bytes[i] = static_cast<uint8_t>(value >> (8 * i));
        }
        if (accept_bytes(reinterpret_cast<const char*>(bytes), sizeof(bytes))) {
            offset_ += sizeof(bytes);
        }
    }

    uint64_t frame_ = 0;
    uint64_t tick_ = 0;
    uint64_t offset_ = 0;
    std::string error_;
};

class RecordingTrace final : public Trace {
public:
    bool open(const std::string& path) override;
    bool finish() override;

private:
    bool accept_bytes(const char* data, size_t count) override;
    std::ofstream stream_;
};

class ValidatingTrace final : public Trace {
public:
    bool open(const std::string& path) override;
    bool finish() override;

private:
    bool accept_bytes(const char* data, size_t count) override;
    std::ifstream stream_;
};

}  // namespace pocket

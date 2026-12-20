#include "engine/trace.h"

#include <cstring>

namespace pocket {
namespace {

constexpr char kHeader[] = "PLTRACE\x01";
constexpr size_t kHeaderSize = sizeof(kHeader) - 1;

std::string hex_bytes(const char* bytes, size_t count) {
    constexpr char digits[] = "0123456789abcdef";
    std::string result;
    for (size_t i = 0; i < count; ++i) {
        const auto byte = static_cast<unsigned char>(bytes[i]);
        if (i != 0) result += ' ';
        result += digits[byte >> 4];
        result += digits[byte & 15];
    }
    return result;
}

}  // namespace

bool Trace::fail(std::string_view detail) {
    if (!has_error()) {
        error_ = "frame " + std::to_string(frame_) + " tick " + std::to_string(tick_) +
                 " payload byte " + std::to_string(offset_) + ": ";
        error_ += detail;
    }
    return false;
}

bool RecordingTrace::open(const std::string& path) {
    stream_.open(path, std::ios::binary | std::ios::trunc);
    if (!stream_) return fail("could not open trace for writing");
    return accept_bytes(kHeader, kHeaderSize);
}

bool RecordingTrace::finish() {
    if (has_error()) return false;
    stream_.close();
    return stream_ ? true : fail("could not finish writing trace");
}

bool RecordingTrace::accept_bytes(const char* data, size_t count) {
    if (!stream_.write(data, static_cast<std::streamsize>(count))) return fail("could not write trace");
    return true;
}

bool ValidatingTrace::open(const std::string& path) {
    stream_.open(path, std::ios::binary);
    if (!stream_) return fail("could not open reference trace for reading");
    char header[kHeaderSize];
    if (!stream_.read(header, kHeaderSize) || std::memcmp(header, kHeader, kHeaderSize) != 0) {
        return fail("not a Pocket Lab trace v1 file");
    }
    return true;
}

bool ValidatingTrace::finish() {
    if (has_error()) return false;
    if (stream_.peek() != std::char_traits<char>::eof()) return fail("unconsumed reference trace data");
    if (stream_.bad()) return fail("could not finish reading reference trace");
    return true;
}

bool ValidatingTrace::accept_bytes(const char* data, size_t count) {
    char expected[sizeof(uint64_t)];  // Each call emits one scalar, at most 64 bits.
    if (count > sizeof(expected)) return fail("trace value too large");
    if (!stream_.read(expected, static_cast<std::streamsize>(count))) {
        return fail(stream_.eof() ? "reference trace ended before the next value" :
                                    "could not read reference trace");
    }
    if (std::memcmp(expected, data, count) != 0) {
        return fail("expected [" + hex_bytes(expected, count) + "] actual [" + hex_bytes(data, count) + "]");
    }
    return true;
}

}  // namespace pocket

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace pocket {

// SHA-256 (FIPS 180-4), for the sign-up proof of work. Not used for
// anything secret.
class Sha256 {
public:
    using Digest = std::array<uint8_t, 32>;

    void update(const void* data, size_t size);
    void update(std::string_view text) { update(text.data(), text.size()); }
    Digest finish();

    static Digest hash(std::string_view text);

private:
    void compress(const uint8_t* block);

    uint32_t state_[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                          0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    uint8_t buffer_[64] = {};
    size_t buffered_ = 0;
    uint64_t total_bytes_ = 0;
};

}  // namespace pocket

#include "engine/frame_beat.h"

#include <atomic>

namespace pocket {
namespace {
std::atomic<uint64_t> beats{0};
}  // namespace

void note_frame_beat() { beats.fetch_add(1, std::memory_order_relaxed); }

uint64_t get_frame_beats() { return beats.load(std::memory_order_relaxed); }

}  // namespace pocket

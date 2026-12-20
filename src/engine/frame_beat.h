#pragma once

#include <cstdint>

namespace pocket {

// A count of frames the scene tree has advanced in this process, for a
// watchdog on another thread to tell a slow frame from a running game.
void note_frame_beat();
uint64_t get_frame_beats();

}  // namespace pocket

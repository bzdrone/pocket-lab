#pragma once

#include <memory>

#include "engine/net/connection.h"

namespace pocket {

class RecordingSlot;

// Creates a non-blocking TCP ConnectionFactory backed by OS sockets. With a
// slot, sockets made during a session recording record every OS call's
// answer, and sockets made during playback read them back instead.
std::unique_ptr<ConnectionFactory> create_tcp_connection_factory(const RecordingSlot* slot = nullptr);

}  // namespace pocket

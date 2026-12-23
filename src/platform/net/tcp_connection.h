#pragma once

#include <memory>
#include <string>
#include <vector>

#include "engine/net/connection.h"

namespace pocket {

class RecordingSlot;

// Creates a non-blocking TCP ConnectionFactory backed by OS sockets. With a
// slot, sockets made during a session recording record every OS call's
// answer, and sockets made during playback read them back instead.
//
// Its listeners also accept browsers, over WebSockets on the same port, from
// the pages is_websocket_origin_allowed() lets in; `web_origins` adds to them.
std::unique_ptr<ConnectionFactory> create_tcp_connection_factory(const RecordingSlot* slot = nullptr,
                                                                 std::vector<std::string> web_origins = {});

}  // namespace pocket

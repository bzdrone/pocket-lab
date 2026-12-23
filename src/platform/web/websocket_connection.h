#pragma once

#include <memory>

#include "engine/net/connection.h"

namespace pocket {

// Connects to rooms through the browser's WebSockets. A page can't accept
// connections, so listen() always returns a closed listener.
std::unique_ptr<ConnectionFactory> create_websocket_connection_factory();

}  // namespace pocket

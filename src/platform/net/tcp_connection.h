#pragma once

#include <memory>

#include "engine/net/connection.h"

namespace pocket {

// Creates a non-blocking TCP ConnectionFactory backed by OS sockets.
std::unique_ptr<ConnectionFactory> create_tcp_connection_factory();

}  // namespace pocket

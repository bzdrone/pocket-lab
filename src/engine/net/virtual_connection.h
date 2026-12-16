#pragma once

#include <memory>

#include "engine/net/connection.h"

namespace pocket {

struct ConnectionPair {
    std::unique_ptr<Connection> a;
    std::unique_ptr<Connection> b;
};

// Two connected in-process Connection endpoints. Closing one side leaves
// already-queued outbound messages readable by the peer before it observes
// State::Closed (matching TcpConnection's drain-before-close behavior).
ConnectionPair create_virtual_connection_pair();

}  // namespace pocket

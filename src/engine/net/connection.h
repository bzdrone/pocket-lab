#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace pocket {

// Delivery guarantee requested for a message sent over a Connection.
// Transports that satisfy Reliable naturally (such as TCP) may deliver
// Unreliable messages reliably too; unreliable datagram transports honor both.
enum class Delivery : uint8_t { Reliable, Unreliable };

// Abstract peer-to-peer message link, independent of the underlying transport.
class Connection {
public:
    enum class State : uint8_t { Connecting, Connected, Closed };

    virtual ~Connection() = default;
    virtual State get_state() const = 0;
    virtual bool is_connected() const { return get_state() == State::Connected; }

    virtual bool send(std::string_view message, Delivery delivery = Delivery::Reliable) = 0;
    virtual void poll(std::vector<std::string>* incoming) = 0;
    virtual void close() = 0;
};

// Accepts incoming peer connections for a host.
class ConnectionListener {
public:
    virtual ~ConnectionListener() = default;
    virtual bool is_open() const = 0;
    virtual uint16_t get_port() const = 0;
    virtual std::unique_ptr<Connection> accept() = 0;
    virtual void close() = 0;
};

// Boundary for creating listeners and outbound peer connections.
class ConnectionFactory {
public:
    virtual ~ConnectionFactory() = default;
    virtual std::unique_ptr<ConnectionListener> listen(uint16_t port) = 0;
    virtual std::unique_ptr<Connection> connect(std::string_view address, uint16_t port) = 0;
};

}  // namespace pocket

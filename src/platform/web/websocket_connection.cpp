#include "platform/web/websocket_connection.h"

#include <cstddef>
#include <string>

#include <emscripten.h>

// The browser receives between frames; messages wait here until poll().
EM_JS_DEPS(pocket_sockets, "$UTF8ToString");

// An id, or 0 if the browser won't try: an HTTPS page may only reach a plain
// address on the same computer or network.
EM_JS(int, open_socket, (const char* url), {
    const sockets = Module.pocketSockets ||= { last: 0, open: new Map() };
    let socket;
    try {
        socket = new WebSocket(UTF8ToString(url));
    } catch (error) {
        console.warn(error.message);
        return 0;
    }
    socket.binaryType = 'arraybuffer';
    const entry = { socket, inbox: [] };
    socket.onmessage = ({ data }) => {
        if (data instanceof ArrayBuffer) entry.inbox.push(new Uint8Array(data));
    };
    sockets.open.set(++sockets.last, entry);
    return sockets.last;
})

// WebSocket.readyState: 0 connecting, 1 open, 2 closing, 3 closed.
EM_JS(int, get_socket_state, (int id), {
    return Module.pocketSockets.open.get(id).socket.readyState;
})

EM_JS(void, send_on_socket, (int id, const char* data, size_t size), {
    Module.pocketSockets.open.get(id).socket.send(HEAPU8.slice(data, data + size));
})

// The next message's size, or -1 if there is none.
EM_JS(int, get_next_message_size, (int id), {
    return Module.pocketSockets.open.get(id).inbox[0]?.length ?? -1;
})

EM_JS(void, take_next_message, (int id, char* out), {
    HEAPU8.set(Module.pocketSockets.open.get(id).inbox.shift(), out);
})

EM_JS(void, close_socket, (int id), {
    const { socket } = Module.pocketSockets.open.get(id);
    socket.onmessage = null;
    socket.close();
    Module.pocketSockets.open.delete(id);
})

namespace pocket {
namespace {

constexpr size_t kMaxMessageBytes = 64u * 1024u;

class WebSocketConnection final : public Connection {
public:
    explicit WebSocketConnection(const std::string& url)
        : id_(open_socket(url.c_str())), state_(id_ ? State::Connecting : State::Closed) {}

    ~WebSocketConnection() override { close(); }

    State get_state() const override { return state_; }

    bool send(std::string_view message, Delivery /*delivery*/) override {
        if (state_ != State::Connected || message.size() > kMaxMessageBytes) return false;
        send_on_socket(id_, message.data(), message.size());  // ignored once closing
        return true;
    }

    void poll(std::vector<std::string>* incoming) override {
        if (state_ == State::Closed) return;
        const int state = get_socket_state(id_);
        if (state == 1) state_ = State::Connected;
        for (int size = get_next_message_size(id_); size >= 0; size = get_next_message_size(id_)) {
            std::string message(static_cast<size_t>(size), '\0');
            take_next_message(id_, message.data());
            if (message.size() > kMaxMessageBytes) {
                close();
                return;
            }
            if (incoming) incoming->push_back(std::move(message));
        }
        // Everything that came before the close has been read by now.
        if (state == 3) close();
    }

    void close() override {
        if (state_ == State::Closed) return;
        state_ = State::Closed;
        close_socket(id_);
    }

private:
    int id_;
    State state_;
};

class ClosedListener final : public ConnectionListener {
public:
    bool is_open() const override { return false; }
    uint16_t get_port() const override { return 0; }
    std::unique_ptr<Connection> accept() override { return nullptr; }
    void close() override {}
};

class WebSocketConnectionFactory final : public ConnectionFactory {
public:
    std::unique_ptr<ConnectionListener> listen(uint16_t /*port*/) override {
        return std::make_unique<ClosedListener>();
    }
    std::unique_ptr<Connection> connect(std::string_view address, uint16_t port) override {
        return std::make_unique<WebSocketConnection>("ws://" + std::string(address) + ":" + std::to_string(port) + "/");
    }
};

}  // namespace

std::unique_ptr<ConnectionFactory> create_websocket_connection_factory() {
    return std::make_unique<WebSocketConnectionFactory>();
}

}  // namespace pocket

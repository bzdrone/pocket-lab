#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace pocket {

// The server's half of the WebSocket protocol (RFC 6455), as plain bytes in
// and out; TcpConnection owns the socket. No extensions or subprotocols.

struct WebSocketRequest {
    enum class Status {
        Incomplete,  // read more, then try again
        Valid,
        NotWebSocket,  // some other HTTP request, or a malformed one
    };
    Status status = Status::Incomplete;
    size_t size = 0;  // bytes the request takes up
    std::string key;
    std::string host;    // the address the browser connected to
    std::string origin;  // the page that asked, empty if not given
};

// Reads the opening request at the start of `bytes`.
WebSocketRequest read_websocket_request(std::string_view bytes);
std::string make_websocket_accept(const WebSocketRequest& request);
// An HTTP answer that ends the connection, such as "403 Forbidden".
std::string make_http_refusal(std::string_view status);

// Whether a room lets the page that sent the request join. Any page a
// player visits can try to reach a room on their network, so only these may:
// a page on the browser's own computer, a page served from the room's own
// numeric address, and the origins in `allowed`, such as
// "https://example.com". A name in place of a numeric address proves
// nothing, since its owner can point it at the room.
bool is_websocket_origin_allowed(const WebSocketRequest& request, const std::vector<std::string>& allowed);

// Adds one whole message, or a closing frame, to `out`.
void append_websocket_message(std::string* out, std::string_view message);
void append_websocket_close(std::string* out, uint16_t code);

// Takes the browser's frames apart into messages.
class WebSocketReader {
public:
    explicit WebSocketReader(size_t max_message) : max_message_(max_message) {}

    // Removes whole frames from `bytes`, adding their messages to `messages`
    // (which may be null) and any answers the browser is owed to `replies`.
    // False once the connection is over; `replies` then ends with a close.
    bool read(std::string* bytes, std::vector<std::string>* messages, std::string* replies);

private:
    size_t max_message_;
    bool in_message_ = false;
    std::string message_;  // the parts so far of a message sent in parts
};

}  // namespace pocket

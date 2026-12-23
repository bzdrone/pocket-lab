#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include "platform/net/tcp_connection.h"

#include <algorithm>
#include <cstring>
#include <mutex>
#include <utility>

#include "engine/recording.h"
#include "platform/net/websocket.h"

namespace pocket {
namespace {

constexpr uint32_t kMaxMessageBytes = 64u * 1024u;

#ifdef _WIN32
using SocketHandle = SOCKET;
constexpr SocketHandle kInvalidSocket = INVALID_SOCKET;

void ensure_sockets_init() {
    static std::once_flag once;
    std::call_once(once, []() {
        WSADATA wsa{};
        (void)WSAStartup(MAKEWORD(2, 2), &wsa);
    });
}

void close_raw_socket(SocketHandle s) {
    if (s != kInvalidSocket) closesocket(s);
}

bool last_error_would_block() { return WSAGetLastError() == WSAEWOULDBLOCK; }

bool last_error_in_progress() {
    const int err = WSAGetLastError();
    return err == WSAEWOULDBLOCK || err == WSAEINPROGRESS;
}

bool make_nonblocking(SocketHandle s) {
    u_long mode = 1;
    return ioctlsocket(s, FIONBIO, &mode) == 0;
}

void set_sock_bool(SocketHandle s, int level, int optname) {
    BOOL val = 1;
    (void)setsockopt(s, level, optname, reinterpret_cast<const char*>(&val), sizeof(val));
}
#else
using SocketHandle = int;
constexpr SocketHandle kInvalidSocket = -1;

void ensure_sockets_init() {}

void close_raw_socket(SocketHandle s) {
    if (s >= 0) ::close(s);
}

bool last_error_would_block() { return errno == EAGAIN || errno == EWOULDBLOCK; }

bool last_error_in_progress() { return errno == EINPROGRESS; }

bool make_nonblocking(SocketHandle s) {
    const int flags = fcntl(s, F_GETFL, 0);
    if (flags < 0) return false;
    return fcntl(s, F_SETFL, flags | O_NONBLOCK) == 0;
}

void set_sock_bool(SocketHandle s, int level, int optname) {
    int val = 1;
    (void)setsockopt(s, level, optname, &val, sizeof(val));
}
#endif

int send_flags() {
#ifdef MSG_NOSIGNAL
    return MSG_NOSIGNAL;
#else
    return 0;
#endif
}

uint32_t fnv1a(const char* data, size_t size) {
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < size; ++i) hash = (hash ^ static_cast<uint8_t>(data[i])) * 16777619u;
    return hash;
}

// Every OS socket call goes through here. Recording, each call's result,
// its "would block" outcome and any received bytes go into the session
// recording right after the call returns. In playback the same values come
// back from the recording and the OS is never called: handles are the
// recorded numbers, and an object made in playback never closes a real
// socket. Sends are checked against a hash of what was sent.
class Sys {
public:
    explicit Sys(const RecordingSlot* slot)
        : slot_(slot), generation_(slot ? slot->get_generation() : 0), replay_(slot && slot->is_replaying()) {}

    bool is_replay() const { return replay_; }

    SocketHandle socket() {
        int64_t handle = static_cast<int64_t>(kInvalidSocket);
        if (live()) {
            ensure_sockets_init();
            handle = static_cast<int64_t>(::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
        }
        if (!record(handle)) return kInvalidSocket;
        return static_cast<SocketHandle>(handle);
    }

    bool set_nonblocking(SocketHandle s) {
        uint8_t ok = live() && make_nonblocking(s);
        return record(ok) && ok;
    }

    // Options only tune the socket; their outcome is never read.
    void set_option(SocketHandle s, int level, int optname) {
        if (live()) set_sock_bool(s, level, optname);
    }

    bool bind_and_listen(SocketHandle s, uint16_t port) {
        uint8_t ok = 0;
        if (live()) {
            sockaddr_in addr{};
            addr.sin_family = AF_INET;
            addr.sin_addr.s_addr = htonl(INADDR_ANY);
            addr.sin_port = htons(port);
            ok = ::bind(s, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) == 0 && ::listen(s, 16) == 0;
        }
        return record(ok) && ok;
    }

    uint16_t bound_port(SocketHandle s, uint16_t fallback) {
        uint16_t port = fallback;
        if (live()) {
            sockaddr_in bound{};
            socklen_t bound_len = sizeof(bound);
            if (getsockname(s, reinterpret_cast<sockaddr*>(&bound), &bound_len) == 0) port = ntohs(bound.sin_port);
        }
        return record(port) ? port : fallback;
    }

    // A name lookup; numeric addresses need no system call.
    bool resolve(const std::string& host, in_addr* out) {
        if (inet_pton(AF_INET, host.c_str(), out) == 1) return true;
        uint8_t ok = 0;
        uint32_t address = 0;
        if (live()) {
            ensure_sockets_init();
            addrinfo hints{};
            hints.ai_family = AF_INET;
            hints.ai_socktype = SOCK_STREAM;
            addrinfo* res = nullptr;
            if (getaddrinfo(host.c_str(), nullptr, &hints, &res) == 0 && res) {
                std::memcpy(&address, &reinterpret_cast<const sockaddr_in*>(res->ai_addr)->sin_addr, sizeof(address));
                ok = 1;
            }
            if (res) freeaddrinfo(res);
        }
        if (!record(ok) || !record(address) || !ok) return false;
        std::memcpy(out, &address, sizeof(address));
        return true;
    }

    // 1 connected, 0 in progress, -1 failed.
    int connect(SocketHandle s, const sockaddr_in& addr) {
        int8_t outcome = -1;
        if (live()) {
            const int rc = ::connect(s, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr));
            outcome = rc == 0 ? 1 : (last_error_in_progress() ? 0 : -1);
        }
        return record(outcome) ? outcome : -1;
    }

    // 1 connected, 0 not yet, -1 failed.
    int poll_connect(SocketHandle s) {
        int8_t outcome = -1;
        if (live()) {
            fd_set wfds;
            fd_set efds;
            FD_ZERO(&wfds);
            FD_ZERO(&efds);
            FD_SET(s, &wfds);
            FD_SET(s, &efds);
            timeval tv{0, 0};
#ifdef _WIN32
            const int nfds = 0;
#else
            const int nfds = s + 1;
#endif
            const int ready = ::select(nfds, nullptr, &wfds, &efds, &tv);
            if (ready == 0) {
                outcome = 0;
            } else if (ready > 0) {
                int so_err = 0;
                socklen_t err_len = sizeof(so_err);
                const bool failed = getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&so_err), &err_len) != 0 ||
                                    so_err != 0 || FD_ISSET(s, &efds);
                outcome = failed ? -1 : (FD_ISSET(s, &wfds) ? 1 : 0);
            }
        }
        return record(outcome) ? outcome : -1;
    }

    // Bytes sent, 0 if it would block, -1 failed.
    int send(SocketHandle s, const char* data, int size) {
        int32_t n = -1;
        if (live()) {
            n = static_cast<int32_t>(::send(s, data, size, send_flags()));
            if (n < 0 && last_error_would_block()) n = 0;
            else if (n == 0) n = -1;
        }
        uint32_t hash = fnv1a(data, static_cast<size_t>(size));
        const uint32_t sent = hash;
        if (!record(n) || !record(hash)) return -1;
        if (hash != sent) {
            if (Recording* r = recording()) r->fail("socket send differs from the recording");
            return -1;
        }
        return n;
    }

    // Bytes received, 0 at the peer's end, -2 if it would block, -1 failed.
    int recv(SocketHandle s, char* buf, int size) {
        int32_t n = -1;
        if (live()) {
            n = static_cast<int32_t>(::recv(s, buf, size, 0));
            if (n < 0) n = last_error_would_block() ? -2 : -1;
        }
        if (!record(n)) return -1;
        if (n > size) {
            if (Recording* r = recording()) r->fail("recorded socket read too long");
            return -1;
        }
        if (n > 0 && !exchange(buf, static_cast<size_t>(n))) return -1;
        return n;
    }

    // The new socket, or kInvalidSocket with *would_block set.
    SocketHandle accept(SocketHandle s, bool* would_block) {
        int64_t handle = static_cast<int64_t>(kInvalidSocket);
        uint8_t blocked = 0;
        if (live()) {
            handle = static_cast<int64_t>(::accept(s, nullptr, nullptr));
            if (static_cast<SocketHandle>(handle) == kInvalidSocket) blocked = last_error_would_block();
        }
        if (!record(handle) || !record(blocked)) {
            *would_block = false;
            return kInvalidSocket;
        }
        *would_block = blocked != 0;
        return static_cast<SocketHandle>(handle);
    }

    // A decision that rests on this run's options, which playback lacks.
    bool decide(bool value) {
        uint8_t decided = value;
        return record(decided) && decided;
    }

    void close(SocketHandle s) {
        if (!replay_) close_raw_socket(s);
    }

private:
    Recording* recording() const { return recording_for(slot_, generation_); }
    // Playback never asks the OS, even after its recording has ended.
    bool live() const { return !replay_; }

    bool exchange(void* data, size_t size) {
        Recording* r = recording();
        if (!r) return !replay_;
        return r->exchange(data, size);
    }

    template <class T>
    bool record(T& value) {
        return exchange(&value, sizeof(T));
    }

    const RecordingSlot* slot_;
    uint32_t generation_;
    bool replay_;
};

class TcpConnection final : public Connection {
public:
    TcpConnection(Sys sys, SocketHandle sock, State initial_state) : sys_(sys), sock_(sock), state_(initial_state) {}

    // The listener's end. The other side speaks first, which tells a browser
    // from a native game; anything sent before that waits.
    TcpConnection(Sys sys, SocketHandle sock, const std::vector<std::string>& web_origins)
        : sys_(sys), sock_(sock), state_(State::Connected), format_(Format::Unknown), web_origins_(web_origins) {}

    ~TcpConnection() override { close(); }

    State get_state() const override { return state_; }

    bool send(std::string_view message, Delivery delivery) override {
        (void)delivery;
        if (state_ == State::Closed || message.size() > kMaxMessageBytes) return false;

        if (format_ == Format::Unknown) {
            waiting_.emplace_back(message);
            return true;
        }
        append_message(message);
        if (state_ == State::Connected) flush_send();
        return state_ != State::Closed;
    }

    void poll(std::vector<std::string>* incoming) override {
        if (state_ == State::Closed) return;
        if (state_ == State::Connecting) advance_connect();
        if (state_ != State::Connected) return;

        flush_send();
        if (state_ != State::Connected) return;
        drain_recv(incoming);
    }

    void close() override {
        if (format_ == Format::WebSocket && state_ == State::Connected) {
            // Best effort: whatever doesn't fit in the socket now is lost.
            append_websocket_close(&send_buf_, 1000);
            format_ = Format::Native;  // so that a failed send can't come back here
            flush_send();
        }
        if (sock_ != kInvalidSocket) {
            sys_.close(sock_);
            sock_ = kInvalidSocket;
        }
        state_ = State::Closed;
        send_buf_.clear();
        send_offset_ = 0;
        recv_buf_.clear();
        waiting_.clear();
    }

private:
    enum class Format {
        Native,     // a four-byte length, then the message
        Unknown,    // accepted, and nothing decisive read yet
        WebSocket,  // a browser
    };

    void append_message(std::string_view message) {
        if (format_ == Format::WebSocket) {
            append_websocket_message(&send_buf_, message);
            return;
        }
        const uint32_t len = static_cast<uint32_t>(message.size());
        const size_t old_size = send_buf_.size();
        send_buf_.resize(old_size + 4 + len);
        send_buf_[old_size + 0] = static_cast<char>((len >> 24) & 0xffu);
        send_buf_[old_size + 1] = static_cast<char>((len >> 16) & 0xffu);
        send_buf_[old_size + 2] = static_cast<char>((len >> 8) & 0xffu);
        send_buf_[old_size + 3] = static_cast<char>(len & 0xffu);
        if (len > 0) std::memcpy(send_buf_.data() + old_size + 4, message.data(), len);
    }

    void advance_connect() {
        if (sock_ == kInvalidSocket) {
            state_ = State::Closed;
            return;
        }
        const int outcome = sys_.poll_connect(sock_);
        if (outcome < 0) close();
        else if (outcome > 0) state_ = State::Connected;
    }

    void flush_send() {
        while (send_offset_ < send_buf_.size()) {
            const int chunk = static_cast<int>(
                std::min<size_t>(send_buf_.size() - send_offset_, 32u * 1024u));
            const int n = sys_.send(sock_, send_buf_.data() + send_offset_, chunk);
            if (n > 0) {
                send_offset_ += static_cast<size_t>(n);
            } else if (n == 0) {
                break;
            } else {
                close();
                return;
            }
        }
        if (send_offset_ == send_buf_.size()) {
            send_buf_.clear();
            send_offset_ = 0;
        } else if (send_offset_ > 16u * 1024u) {
            send_buf_.erase(0, send_offset_);
            send_offset_ = 0;
        }
    }

    void drain_recv(std::vector<std::string>* incoming) {
        char buf[4096];
        bool peer_eof = false;
        for (;;) {
            const int n = sys_.recv(sock_, buf, static_cast<int>(sizeof(buf)));
            if (n > 0) {
                recv_buf_.append(buf, static_cast<size_t>(n));
            } else if (n == 0) {
                peer_eof = true;
                break;
            } else if (n == -2) {
                break;
            } else {
                close();
                return;
            }
        }

        if (format_ == Format::Unknown) settle_format();
        if (format_ == Format::Native) read_native(incoming);
        else if (format_ == Format::WebSocket) read_websocket(incoming);
        if (peer_eof) close();
    }

    // "GET " read as a native length would be over a gigabyte.
    void settle_format() {
        if (recv_buf_.size() < 4) return;
        if (!recv_buf_.starts_with("GET ")) {
            settle(Format::Native);
            return;
        }
        const WebSocketRequest request = read_websocket_request(recv_buf_);
        if (request.status == WebSocketRequest::Status::Incomplete) return;
        const bool valid = request.status == WebSocketRequest::Status::Valid;
        if (!valid || !sys_.decide(is_websocket_origin_allowed(request, web_origins_))) {
            send_buf_ = make_http_refusal(valid ? "403 Forbidden" : "426 Upgrade Required\r\nUpgrade: websocket");
            flush_send();
            close();
            return;
        }
        send_buf_ = make_websocket_accept(request);
        recv_buf_.erase(0, request.size);
        settle(Format::WebSocket);
    }

    void settle(Format format) {
        format_ = format;
        for (const std::string& message : waiting_) append_message(message);
        waiting_.clear();
        flush_send();
    }

    void read_websocket(std::vector<std::string>* incoming) {
        const bool open = reader_.read(&recv_buf_, incoming, &send_buf_);
        if (!open) format_ = Format::Native;  // the close is already in send_buf_
        flush_send();
        if (!open) close();
    }

    void read_native(std::vector<std::string>* incoming) {
        size_t pos = 0;
        while (recv_buf_.size() - pos >= 4) {
            const uint8_t* hdr = reinterpret_cast<const uint8_t*>(recv_buf_.data() + pos);
            const uint32_t len = (static_cast<uint32_t>(hdr[0]) << 24) |
                                 (static_cast<uint32_t>(hdr[1]) << 16) |
                                 (static_cast<uint32_t>(hdr[2]) << 8) |
                                 static_cast<uint32_t>(hdr[3]);
            if (len > kMaxMessageBytes) {
                close();
                return;
            }
            if (recv_buf_.size() - pos < 4 + static_cast<size_t>(len)) break;
            if (incoming) incoming->emplace_back(recv_buf_.data() + pos + 4, len);
            pos += 4 + static_cast<size_t>(len);
        }
        if (pos > 0) recv_buf_.erase(0, pos);
    }

    Sys sys_;
    SocketHandle sock_ = kInvalidSocket;
    State state_ = State::Closed;
    std::string send_buf_;
    size_t send_offset_ = 0;
    std::string recv_buf_;
    Format format_ = Format::Native;
    std::vector<std::string> waiting_;  // sent before the format was known
    std::vector<std::string> web_origins_;
    WebSocketReader reader_{kMaxMessageBytes};
};

class TcpConnectionListener final : public ConnectionListener {
public:
    TcpConnectionListener(Sys sys, SocketHandle sock, uint16_t port, std::vector<std::string> web_origins = {})
        : sys_(sys), sock_(sock), port_(port), web_origins_(std::move(web_origins)) {}

    ~TcpConnectionListener() override { close(); }

    bool is_open() const override { return sock_ != kInvalidSocket; }
    uint16_t get_port() const override { return port_; }

    std::unique_ptr<Connection> accept() override {
        if (sock_ == kInvalidSocket) return nullptr;
        bool would_block = false;
        const SocketHandle client = sys_.accept(sock_, &would_block);
        if (client == kInvalidSocket) {
            if (!would_block) close();
            return nullptr;
        }
        if (!sys_.set_nonblocking(client)) {
            sys_.close(client);
            return nullptr;
        }
        sys_.set_option(client, IPPROTO_TCP, TCP_NODELAY);
        return std::make_unique<TcpConnection>(sys_, client, web_origins_);
    }

    void close() override {
        if (sock_ != kInvalidSocket) {
            sys_.close(sock_);
            sock_ = kInvalidSocket;
        }
        port_ = 0;
    }

private:
    Sys sys_;
    SocketHandle sock_ = kInvalidSocket;
    uint16_t port_ = 0;
    std::vector<std::string> web_origins_;
};

class TcpConnectionFactory final : public ConnectionFactory {
public:
    TcpConnectionFactory(const RecordingSlot* slot, std::vector<std::string> web_origins)
        : slot_(slot), web_origins_(std::move(web_origins)) {}

    std::unique_ptr<ConnectionListener> listen(uint16_t port) override {
        Sys sys(slot_);
        const SocketHandle sock = sys.socket();
        if (sock == kInvalidSocket) return std::make_unique<TcpConnectionListener>(sys, kInvalidSocket, 0);

        sys.set_option(sock, SOL_SOCKET, SO_REUSEADDR);
        if (!sys.set_nonblocking(sock) || !sys.bind_and_listen(sock, port)) {
            sys.close(sock);
            return std::make_unique<TcpConnectionListener>(sys, kInvalidSocket, 0);
        }
        return std::make_unique<TcpConnectionListener>(sys, sock, sys.bound_port(sock, port), web_origins_);
    }

    std::unique_ptr<Connection> connect(std::string_view address, uint16_t port) override {
        Sys sys(slot_);
        if (address.empty() || port == 0) {
            return std::make_unique<TcpConnection>(sys, kInvalidSocket, Connection::State::Closed);
        }

        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(port);
        if (!sys.resolve(std::string(address), &addr.sin_addr)) {
            return std::make_unique<TcpConnection>(sys, kInvalidSocket, Connection::State::Closed);
        }

        const SocketHandle sock = sys.socket();
        if (sock == kInvalidSocket) {
            return std::make_unique<TcpConnection>(sys, kInvalidSocket, Connection::State::Closed);
        }
        if (!sys.set_nonblocking(sock)) {
            sys.close(sock);
            return std::make_unique<TcpConnection>(sys, kInvalidSocket, Connection::State::Closed);
        }
        sys.set_option(sock, IPPROTO_TCP, TCP_NODELAY);

        const int outcome = sys.connect(sock, addr);
        if (outcome > 0) return std::make_unique<TcpConnection>(sys, sock, Connection::State::Connected);
        if (outcome == 0) return std::make_unique<TcpConnection>(sys, sock, Connection::State::Connecting);
        sys.close(sock);
        return std::make_unique<TcpConnection>(sys, kInvalidSocket, Connection::State::Closed);
    }

private:
    const RecordingSlot* slot_;
    std::vector<std::string> web_origins_;
};

}  // namespace

std::unique_ptr<ConnectionFactory> create_tcp_connection_factory(const RecordingSlot* slot,
                                                                 std::vector<std::string> web_origins) {
    return std::make_unique<TcpConnectionFactory>(slot, std::move(web_origins));
}

}  // namespace pocket

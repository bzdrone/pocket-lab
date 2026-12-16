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

bool set_nonblocking(SocketHandle s) {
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

bool set_nonblocking(SocketHandle s) {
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

class TcpConnection final : public Connection {
public:
    TcpConnection(SocketHandle sock, State initial_state) : sock_(sock), state_(initial_state) {}

    ~TcpConnection() override { close(); }

    State get_state() const override { return state_; }

    bool send(std::string_view message, Delivery delivery) override {
        (void)delivery;
        if (state_ == State::Closed || message.size() > kMaxMessageBytes) return false;

        const uint32_t len = static_cast<uint32_t>(message.size());
        const size_t old_size = send_buf_.size();
        send_buf_.resize(old_size + 4 + len);
        send_buf_[old_size + 0] = static_cast<char>((len >> 24) & 0xffu);
        send_buf_[old_size + 1] = static_cast<char>((len >> 16) & 0xffu);
        send_buf_[old_size + 2] = static_cast<char>((len >> 8) & 0xffu);
        send_buf_[old_size + 3] = static_cast<char>(len & 0xffu);
        if (len > 0) std::memcpy(send_buf_.data() + old_size + 4, message.data(), len);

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
        if (sock_ != kInvalidSocket) {
            close_raw_socket(sock_);
            sock_ = kInvalidSocket;
        }
        state_ = State::Closed;
        send_buf_.clear();
        send_offset_ = 0;
        recv_buf_.clear();
    }

private:
    void advance_connect() {
        if (sock_ == kInvalidSocket) {
            state_ = State::Closed;
            return;
        }
        fd_set wfds;
        fd_set efds;
        FD_ZERO(&wfds);
        FD_ZERO(&efds);
        FD_SET(sock_, &wfds);
        FD_SET(sock_, &efds);
        timeval tv{0, 0};
#ifdef _WIN32
        const int nfds = 0;
#else
        const int nfds = sock_ + 1;
#endif
        const int ready = ::select(nfds, nullptr, &wfds, &efds, &tv);
        if (ready <= 0) {
            if (ready < 0) close();
            return;
        }
        int so_err = 0;
        socklen_t err_len = sizeof(so_err);
        if (getsockopt(sock_, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&so_err), &err_len) != 0 ||
            so_err != 0 || FD_ISSET(sock_, &efds)) {
            close();
            return;
        }
        if (FD_ISSET(sock_, &wfds)) state_ = State::Connected;
    }

    void flush_send() {
        while (send_offset_ < send_buf_.size()) {
            const int chunk = static_cast<int>(
                std::min<size_t>(send_buf_.size() - send_offset_, 32u * 1024u));
            const int n = static_cast<int>(
                ::send(sock_, send_buf_.data() + send_offset_, chunk, send_flags()));
            if (n > 0) {
                send_offset_ += static_cast<size_t>(n);
            } else if (n < 0 && last_error_would_block()) {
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
            const int n = static_cast<int>(::recv(sock_, buf, sizeof(buf), 0));
            if (n > 0) {
                recv_buf_.append(buf, static_cast<size_t>(n));
            } else if (n == 0) {
                peer_eof = true;
                break;
            } else if (last_error_would_block()) {
                break;
            } else {
                close();
                return;
            }
        }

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
        if (peer_eof) close();
    }

    SocketHandle sock_ = kInvalidSocket;
    State state_ = State::Closed;
    std::string send_buf_;
    size_t send_offset_ = 0;
    std::string recv_buf_;
};

class TcpConnectionListener final : public ConnectionListener {
public:
    TcpConnectionListener(SocketHandle sock, uint16_t port) : sock_(sock), port_(port) {}

    ~TcpConnectionListener() override { close(); }

    bool is_open() const override { return sock_ != kInvalidSocket; }
    uint16_t get_port() const override { return port_; }

    std::unique_ptr<Connection> accept() override {
        if (sock_ == kInvalidSocket) return nullptr;
        const SocketHandle client = ::accept(sock_, nullptr, nullptr);
        if (client == kInvalidSocket) {
            if (!last_error_would_block()) close();
            return nullptr;
        }
        if (!set_nonblocking(client)) {
            close_raw_socket(client);
            return nullptr;
        }
        set_sock_bool(client, IPPROTO_TCP, TCP_NODELAY);
        return std::make_unique<TcpConnection>(client, Connection::State::Connected);
    }

    void close() override {
        if (sock_ != kInvalidSocket) {
            close_raw_socket(sock_);
            sock_ = kInvalidSocket;
        }
        port_ = 0;
    }

private:
    SocketHandle sock_ = kInvalidSocket;
    uint16_t port_ = 0;
};

class TcpConnectionFactory final : public ConnectionFactory {
public:
    std::unique_ptr<ConnectionListener> listen(uint16_t port) override {
        ensure_sockets_init();
        const SocketHandle sock = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (sock == kInvalidSocket) return std::make_unique<TcpConnectionListener>(kInvalidSocket, 0);

        set_sock_bool(sock, SOL_SOCKET, SO_REUSEADDR);
        if (!set_nonblocking(sock)) {
            close_raw_socket(sock);
            return std::make_unique<TcpConnectionListener>(kInvalidSocket, 0);
        }

        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_ANY);
        addr.sin_port = htons(port);
        if (::bind(sock, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0 ||
            ::listen(sock, 16) != 0) {
            close_raw_socket(sock);
            return std::make_unique<TcpConnectionListener>(kInvalidSocket, 0);
        }

        sockaddr_in bound{};
        socklen_t bound_len = sizeof(bound);
        uint16_t bound_port = port;
        if (getsockname(sock, reinterpret_cast<sockaddr*>(&bound), &bound_len) == 0) {
            bound_port = ntohs(bound.sin_port);
        }
        return std::make_unique<TcpConnectionListener>(sock, bound_port);
    }

    std::unique_ptr<Connection> connect(std::string_view address, uint16_t port) override {
        ensure_sockets_init();
        if (address.empty() || port == 0) {
            return std::make_unique<TcpConnection>(kInvalidSocket, Connection::State::Closed);
        }

        const std::string host(address);
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(port);
        if (inet_pton(AF_INET, host.c_str(), &addr.sin_addr) != 1) {
            addrinfo hints{};
            hints.ai_family = AF_INET;
            hints.ai_socktype = SOCK_STREAM;
            addrinfo* res = nullptr;
            if (getaddrinfo(host.c_str(), nullptr, &hints, &res) != 0 || !res) {
                if (res) freeaddrinfo(res);
                return std::make_unique<TcpConnection>(kInvalidSocket, Connection::State::Closed);
            }
            const auto* resolved = reinterpret_cast<const sockaddr_in*>(res->ai_addr);
            addr.sin_addr = resolved->sin_addr;
            freeaddrinfo(res);
        }

        const SocketHandle sock = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (sock == kInvalidSocket) {
            return std::make_unique<TcpConnection>(kInvalidSocket, Connection::State::Closed);
        }
        if (!set_nonblocking(sock)) {
            close_raw_socket(sock);
            return std::make_unique<TcpConnection>(kInvalidSocket, Connection::State::Closed);
        }
        set_sock_bool(sock, IPPROTO_TCP, TCP_NODELAY);

        const int rc = ::connect(sock, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr));
        if (rc == 0) {
            return std::make_unique<TcpConnection>(sock, Connection::State::Connected);
        }
        if (last_error_in_progress()) {
            return std::make_unique<TcpConnection>(sock, Connection::State::Connecting);
        }
        close_raw_socket(sock);
        return std::make_unique<TcpConnection>(kInvalidSocket, Connection::State::Closed);
    }
};

}  // namespace

std::unique_ptr<ConnectionFactory> create_tcp_connection_factory() {
    return std::make_unique<TcpConnectionFactory>();
}

}  // namespace pocket

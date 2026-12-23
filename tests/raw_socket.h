#pragma once

// A plain TCP client for tests, sending exactly the bytes it is given.
// Include this first: Windows wants winsock2.h before anything else.

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <cstdint>
#include <string>

namespace pocket {

class RawSocket {
public:
    // Connects to this computer. A TCP listener must already be open, which
    // on Windows also means the socket library has been started.
    explicit RawSocket(uint16_t port) : socket_(::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP)) {
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        address.sin_port = htons(port);
        (void)::connect(socket_, reinterpret_cast<const sockaddr*>(&address), sizeof(address));
#ifdef _WIN32
        u_long on = 1;
        (void)ioctlsocket(socket_, FIONBIO, &on);
#endif
    }
    ~RawSocket() {
#ifdef _WIN32
        closesocket(socket_);
#else
        ::close(socket_);
#endif
    }
    RawSocket(const RawSocket&) = delete;
    RawSocket& operator=(const RawSocket&) = delete;

    void send(const std::string& bytes) {
        (void)::send(socket_, bytes.data(), static_cast<int>(bytes.size()), 0);
    }

    // Reads what has arrived, without waiting; returns everything so far.
    const std::string& receive() {
#ifdef _WIN32
        constexpr int kFlags = 0;
#else
        constexpr int kFlags = MSG_DONTWAIT;
#endif
        char bytes[4096];
        for (;;) {
            const auto n = ::recv(socket_, bytes, sizeof(bytes), kFlags);
            if (n <= 0) return received_;
            received_.append(bytes, static_cast<size_t>(n));
        }
    }
    const std::string& received() const { return received_; }

private:
#ifdef _WIN32
    SOCKET socket_;
#else
    int socket_;
#endif
    std::string received_;
};

}  // namespace pocket

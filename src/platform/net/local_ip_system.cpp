#include "platform/net/local_ip_system.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <cstring>
#include <string>

namespace pocket {

namespace {

#ifdef _WIN32
using SocketHandle = SOCKET;
constexpr SocketHandle kInvalidSocket = INVALID_SOCKET;
void close_socket(SocketHandle s) { closesocket(s); }
#else
using SocketHandle = int;
constexpr SocketHandle kInvalidSocket = -1;
void close_socket(SocketHandle s) { close(s); }
#endif

bool probe_udp_ipv4(const std::string& host, std::string* out) {
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    hints.ai_protocol = IPPROTO_UDP;

    addrinfo* res = nullptr;
    if (getaddrinfo(host.c_str(), "443", &hints, &res) != 0 || !res) return false;

    bool ok = false;
    for (addrinfo* p = res; p != nullptr && !ok; p = p->ai_next) {
        if (p->ai_family != AF_INET) continue;
        SocketHandle sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (sock == kInvalidSocket) continue;
        if (connect(sock, p->ai_addr, static_cast<socklen_t>(p->ai_addrlen)) == 0) {
            sockaddr_in local{};
            socklen_t len = static_cast<socklen_t>(sizeof(local));
            if (getsockname(sock, reinterpret_cast<sockaddr*>(&local), &len) == 0) {
                char buf[INET_ADDRSTRLEN] = {};
                if (inet_ntop(AF_INET, &local.sin_addr, buf, sizeof(buf))) {
                    *out = buf;
                    ok = !out->empty();
                }
            }
        }
        close_socket(sock);
    }
    freeaddrinfo(res);
    return ok;
}

}  // namespace

SystemLocalIpProvider::SystemLocalIpProvider() {
#ifdef _WIN32
    WSADATA wsa{};
    ready_ = WSAStartup(MAKEWORD(2, 2), &wsa) == 0;
#else
    ready_ = true;
#endif
}

SystemLocalIpProvider::~SystemLocalIpProvider() {
#ifdef _WIN32
    if (ready_) WSACleanup();
#endif
}

std::string SystemLocalIpProvider::detect_local_ipv4(std::string_view service_url) {
    if (!ready_) return {};
    const std::string host = target_host_for_local_ip(service_url);
    std::string ip;
    if (probe_udp_ipv4(host, &ip)) return ip;
    if (host != "192.0.2.1" && probe_udp_ipv4("192.0.2.1", &ip)) return ip;
    return {};
}

}  // namespace pocket

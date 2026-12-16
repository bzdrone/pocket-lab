#pragma once

#include <string>
#include <string_view>
#include <utility>

namespace pocket {

// Resolves this host's outbound local IPv4 address for server browser
// registration (docs/SERVER-BROWSER.md). Implemented behind the platform
// boundary; tests use FixedLocalIpProvider.
class LocalIpProvider {
public:
    virtual ~LocalIpProvider() = default;
    virtual std::string detect_local_ipv4(std::string_view service_url) = 0;
};

// Returns the target host for connectionless UDP local-IPv4 probing. Falls back
// to "192.0.2.1" when service_url is empty, localhost, or a loopback IPv4 so
// local test runs do not resolve 127.0.0.1.
std::string target_host_for_local_ip(std::string_view service_url);

class FixedLocalIpProvider : public LocalIpProvider {
public:
    explicit FixedLocalIpProvider(std::string ip) : ip_(std::move(ip)) {}
    std::string detect_local_ipv4(std::string_view /*service_url*/) override { return ip_; }

private:
    std::string ip_;
};

}  // namespace pocket

#include "engine/online/local_ip.h"

namespace pocket {

std::string target_host_for_local_ip(std::string_view service_url) {
    const std::string_view fallback = "192.0.2.1";
    const size_t scheme = service_url.find("://");
    if (scheme == std::string_view::npos) return std::string(fallback);
    std::string_view authority = service_url.substr(scheme + 3);
    const size_t slash = authority.find('/');
    if (slash != std::string_view::npos) authority = authority.substr(0, slash);
    if (authority.empty()) return std::string(fallback);

    // Strip optional :port (IPv6 literals in brackets aren't valid IPv4 targets).
    if (authority.front() == '[') return std::string(fallback);
    const size_t colon = authority.rfind(':');
    const std::string_view host = colon == std::string_view::npos ? authority : authority.substr(0, colon);

    if (host.empty() || host == "localhost" || host.rfind("127.", 0) == 0) {
        return std::string(fallback);
    }
    return std::string(host);
}

}  // namespace pocket

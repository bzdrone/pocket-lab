#pragma once

#include "engine/online/local_ip.h"

namespace pocket {

// Determines the host's outbound local IPv4 address using a connectionless
// UDP socket connect() + getsockname() (zero packets sent).
class SystemLocalIpProvider : public LocalIpProvider {
public:
    SystemLocalIpProvider();
    ~SystemLocalIpProvider() override;
    SystemLocalIpProvider(const SystemLocalIpProvider&) = delete;
    SystemLocalIpProvider& operator=(const SystemLocalIpProvider&) = delete;

    std::string detect_local_ipv4(std::string_view service_url) override;

private:
    bool ready_ = false;
};

}  // namespace pocket

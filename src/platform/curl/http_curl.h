#pragma once

#include "engine/online/http.h"

namespace pocket {

// HTTPS through libcurl. On Windows it uses the system's TLS (Schannel) and
// certificate store; on Linux and the handheld it uses mbedTLS with the
// system CA bundle. Create one before starting threads that use it.
class CurlTransport : public HttpTransport {
public:
    CurlTransport();
    ~CurlTransport() override;
    CurlTransport(const CurlTransport&) = delete;
    CurlTransport& operator=(const CurlTransport&) = delete;

    bool is_ready() const { return ready_; }
    HttpResponse send(const HttpRequest& request) override;

private:
    bool ready_ = false;
};

}  // namespace pocket

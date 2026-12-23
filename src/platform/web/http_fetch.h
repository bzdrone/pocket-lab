#pragma once

#include <vector>

#include "engine/online/http.h"

namespace pocket {

// HTTPS through the browser's fetch(). The service has to accept requests
// from this page's address, or the browser reports no response at all.
class FetchTransport final : public HttpTransport {
public:
    ~FetchTransport() override;

    bool is_blocking() const override { return false; }
    void start(HttpCall& call) override;
    void cancel(HttpCall& call) override;
    void poll() override;

private:
    struct Pending {
        int id;
        HttpCall* call;
    };
    std::vector<Pending> pending_;
};

}  // namespace pocket

#pragma once

#include <string>
#include <vector>

namespace pocket {

struct HttpRequest {
    std::string method = "GET";  // GET, POST, PUT or DELETE
    std::string url;
    std::vector<std::string> headers;  // "Name: value"
    std::string body;
};

struct HttpResponse {
    // The HTTP status, or 0 if no response arrived (no network, timeout,
    // TLS failure); `error` then says why.
    int status = 0;
    std::string body;
    std::string error;
};

// Sends HTTPS requests. Device-specific: implemented by the platform layer
// (libcurl on Windows). `send` blocks, so call it off the game thread; it
// may be called from one thread at a time.
class HttpTransport {
public:
    virtual ~HttpTransport() = default;
    virtual HttpResponse send(const HttpRequest& request) = 0;
};

}  // namespace pocket

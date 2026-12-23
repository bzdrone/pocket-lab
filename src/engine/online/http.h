#pragma once

#include <coroutine>
#include <string>
#include <utility>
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

class HttpCall;

// Sends HTTPS requests. Device-specific: implemented by the platform layer.
//
// A blocking transport (libcurl) overrides send(); use it off the game
// thread, from one thread at a time. One that can't block (a browser)
// overrides the rest; use it on the game thread, which must poll() it.
class HttpTransport {
public:
    virtual ~HttpTransport() = default;

    virtual HttpResponse send(const HttpRequest& /*request*/) { return {0, "", "this transport can't block"}; }

    virtual bool is_blocking() const { return true; }
    // Begins `call`, which stays where it is until it finishes or is cancelled.
    virtual void start(HttpCall& call);
    virtual void cancel(HttpCall& /*call*/) {}
    // Finishes the calls whose responses have arrived.
    virtual void poll() {}
};

// One request, made by awaiting it: `co_await call` gives the response.
class HttpCall {
public:
    HttpCall(HttpTransport& transport, HttpRequest request)
        : transport_(transport), request_(std::move(request)) {}
    ~HttpCall() {
        if (started_ && !done_) transport_.cancel(*this);
    }
    HttpCall(const HttpCall&) = delete;
    HttpCall& operator=(const HttpCall&) = delete;

    const HttpRequest& get_request() const { return request_; }

    // For the transport. The awaiting work goes on inside this call.
    void finish(HttpResponse response) {
        response_ = std::move(response);
        done_ = true;
        if (waiting_) waiting_.resume();
    }

    // For co_await.
    bool await_ready() {
        started_ = true;
        transport_.start(*this);
        return done_;
    }
    void await_suspend(std::coroutine_handle<> waiting) { waiting_ = waiting; }
    HttpResponse await_resume() { return std::move(response_); }

private:
    HttpTransport& transport_;
    HttpRequest request_;
    HttpResponse response_;
    std::coroutine_handle<> waiting_;
    bool started_ = false;
    bool done_ = false;
};

inline void HttpTransport::start(HttpCall& call) { call.finish(send(call.get_request())); }

}  // namespace pocket

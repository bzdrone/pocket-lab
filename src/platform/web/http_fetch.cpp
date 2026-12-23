#include "platform/web/http_fetch.h"

#include <cstddef>
#include <string>
#include <utility>

#include <emscripten.h>

EM_JS_DEPS(pocket_fetch, "$UTF8ToString");

// Headers are "Name: value" lines. A reply over 128 KB is refused, as on
// other platforms: the service's own are small.
EM_JS(int, start_fetch, (const char* method, const char* url, const char* headers, const char* body, size_t size), {
    const calls = Module.pocketFetches ||= { last: 0, open: new Map() };
    const id = ++calls.last;
    const call = { status: -1, body: new Uint8Array(0), stop: new AbortController() };
    calls.open.set(id, call);
    const verb = UTF8ToString(method);
    const lines = UTF8ToString(headers).split('\n').filter(Boolean);
    const timer = setTimeout(() => call.stop.abort(), 20000);
    (async () => {
        const response = await fetch(UTF8ToString(url), {
            method: verb,
            headers: lines.map((line) => [line.slice(0, line.indexOf(':')), line.slice(line.indexOf(':') + 1).trim()]),
            body: verb === 'POST' || verb === 'PUT' ? HEAPU8.slice(body, body + size) : undefined,
            credentials: 'omit',
            redirect: 'error',
            signal: call.stop.signal,
        });
        const bytes = new Uint8Array(await response.arrayBuffer());
        if (bytes.length > 128 * 1024) throw new Error('reply too large');
        call.body = bytes;
        call.status = response.status;
    })().catch(() => { call.status = 0; }).finally(() => clearTimeout(timer));
    return id;
})

// The HTTP status, 0 if no response came, or -1 while waiting.
EM_JS(int, get_fetch_status, (int id), { return Module.pocketFetches.open.get(id).status; })
EM_JS(int, get_fetch_size, (int id), { return Module.pocketFetches.open.get(id).body.length; })
EM_JS(void, copy_fetch_body, (int id, char* out), { HEAPU8.set(Module.pocketFetches.open.get(id).body, out); })
EM_JS(void, end_fetch, (int id), {
    Module.pocketFetches.open.get(id).stop.abort();
    Module.pocketFetches.open.delete(id);
})

namespace pocket {

FetchTransport::~FetchTransport() {
    for (const Pending& pending : pending_) end_fetch(pending.id);
}

void FetchTransport::start(HttpCall& call) {
    const HttpRequest& request = call.get_request();
    std::string headers;
    for (const std::string& header : request.headers) headers += header + "\n";
    const int id = start_fetch(request.method.c_str(), request.url.c_str(), headers.c_str(), request.body.data(),
                               request.body.size());
    pending_.push_back({id, &call});
}

void FetchTransport::cancel(HttpCall& call) {
    std::erase_if(pending_, [&call](const Pending& pending) {
        if (pending.call != &call) return false;
        end_fetch(pending.id);
        return true;
    });
}

void FetchTransport::poll() {
    // Finishing a call may start the next one, so take each off the list first.
    for (size_t i = 0; i < pending_.size();) {
        const Pending pending = pending_[i];
        HttpResponse response;
        response.status = get_fetch_status(pending.id);
        if (response.status < 0) {
            ++i;
            continue;
        }
        response.body.resize(static_cast<size_t>(get_fetch_size(pending.id)));
        copy_fetch_body(pending.id, response.body.data());
        if (response.status == 0) response.error = "no response";
        end_fetch(pending.id);
        pending_.erase(pending_.begin() + static_cast<std::ptrdiff_t>(i));
        pending.call->finish(std::move(response));
    }
}

}  // namespace pocket

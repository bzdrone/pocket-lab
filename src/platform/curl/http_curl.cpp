#include "platform/curl/http_curl.h"

#include <curl/curl.h>

#include <string>

#ifndef _WIN32
#include <cstdlib>
#include <filesystem>
#include <system_error>
#endif

namespace pocket {

namespace {

// Replies from the game services backend are small; anything larger is refused.
constexpr size_t kMaxBody = 128 * 1024;

size_t append_body(char* data, size_t size, size_t count, void* user) {
    std::string* body = static_cast<std::string*>(user);
    const size_t bytes = size * count;
    if (body->size() + bytes > kMaxBody) return 0;  // aborts the transfer
    body->append(data, bytes);
    return bytes;
}

#ifndef _WIN32
std::string find_ca_bundle() {
    auto exists = [](const char* path) {
        if (!path || !*path) return false;
        std::error_code ec;
        return std::filesystem::is_regular_file(path, ec) && !ec;
    };
    const char* candidates[] = {
        std::getenv("CURL_CA_BUNDLE"),
        std::getenv("SSL_CERT_FILE"),
        "/etc/ssl/certs/ca-certificates.crt",  // Knulli / Buildroot / Debian / Ubuntu
        "/etc/ssl/cert.pem",                   // Alpine / BSD
        "/etc/pki/tls/certs/ca-bundle.crt",    // Fedora / RHEL
    };
    for (const char* path : candidates) {
        if (exists(path)) return path;
    }
    return {};
}
#endif

}  // namespace

CurlTransport::CurlTransport() { ready_ = curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK; }

CurlTransport::~CurlTransport() {
    if (ready_) curl_global_cleanup();
}

HttpResponse CurlTransport::send(const HttpRequest& request) {
    HttpResponse response;
    if (!ready_) {
        response.error = "HTTPS is not available";
        return response;
    }
    CURL* curl = curl_easy_init();
    if (!curl) {
        response.error = "HTTPS is not available";
        return response;
    }

    curl_slist* headers = nullptr;
    for (const std::string& header : request.headers) headers = curl_slist_append(headers, header.c_str());

    char error[CURL_ERROR_SIZE] = {};
    curl_easy_setopt(curl, CURLOPT_URL, request.url.c_str());
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "https,http");  // http only reaches the local test server
    curl_easy_setopt(curl, CURLOPT_IPRESOLVE, CURL_IPRESOLVE_V4);
#ifndef _WIN32
    const std::string ca_bundle = find_ca_bundle();
    if (!ca_bundle.empty()) curl_easy_setopt(curl, CURLOPT_CAINFO, ca_bundle.c_str());
#endif
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);  // called off the main thread
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 20L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "PocketLab");
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, error);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, append_body);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response.body);
    if (request.method == "POST" || request.method == "PUT") {
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, request.body.c_str());
        curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, static_cast<long>(request.body.size()));
    }
    if (request.method != "GET" && request.method != "POST") {
        curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, request.method.c_str());
    }

    const CURLcode result = curl_easy_perform(curl);
    if (result == CURLE_OK) {
        long status = 0;
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
        response.status = static_cast<int>(status);
    } else {
        response.status = 0;
        response.body.clear();
        response.error = error[0] ? error : curl_easy_strerror(result);
    }

    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    return response;
}

}  // namespace pocket

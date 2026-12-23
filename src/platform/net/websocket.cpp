#include "platform/net/websocket.h"

#include <algorithm>
#include <array>
#include <charconv>

namespace pocket {
namespace {

constexpr size_t kMaxRequestBytes = 8u * 1024u;

enum Opcode : uint8_t { kContinuation = 0, kText = 1, kBinary = 2, kClose = 8, kPing = 9, kPong = 10 };

enum CloseCode : uint16_t { kNormal = 1000, kProtocolError = 1002, kTooBig = 1009 };

// SHA-1 (FIPS 180-4). The handshake asks for it by name; it protects nothing.
std::array<uint8_t, 20> sha1(std::string text) {
    const uint64_t bits = static_cast<uint64_t>(text.size()) * 8;
    text.push_back('\x80');
    while (text.size() % 64 != 56) text.push_back('\0');
    for (int shift = 56; shift >= 0; shift -= 8) text.push_back(static_cast<char>((bits >> shift) & 0xffu));

    const auto rotate = [](uint32_t v, int n) { return (v << n) | (v >> (32 - n)); };
    uint32_t h[5] = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0};
    for (size_t block = 0; block < text.size(); block += 64) {
        uint32_t w[80];
        for (size_t i = 0; i < 16; ++i) {
            w[i] = 0;
            for (size_t b = 0; b < 4; ++b) w[i] = (w[i] << 8) | static_cast<uint8_t>(text[block + i * 4 + b]);
        }
        for (size_t i = 16; i < 80; ++i) w[i] = rotate(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (size_t i = 0; i < 80; ++i) {
            uint32_t f, k;
            if (i < 20) f = (b & c) | (~b & d), k = 0x5a827999;
            else if (i < 40) f = b ^ c ^ d, k = 0x6ed9eba1;
            else if (i < 60) f = (b & c) | (b & d) | (c & d), k = 0x8f1bbcdc;
            else f = b ^ c ^ d, k = 0xca62c1d6;
            const uint32_t next = rotate(a, 5) + f + e + k + w[i];
            e = d;
            d = c;
            c = rotate(b, 30);
            b = a;
            a = next;
        }
        h[0] += a, h[1] += b, h[2] += c, h[3] += d, h[4] += e;
    }
    std::array<uint8_t, 20> out{};
    for (size_t i = 0; i < out.size(); ++i) out[i] = static_cast<uint8_t>(h[i / 4] >> (24 - 8 * (i % 4)));
    return out;
}

template <size_t N>
std::string base64(const std::array<uint8_t, N>& data) {
    constexpr char kDigits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (size_t i = 0; i < N; i += 3) {
        uint32_t group = static_cast<uint32_t>(data[i]) << 16;
        if (i + 1 < N) group |= static_cast<uint32_t>(data[i + 1]) << 8;
        if (i + 2 < N) group |= data[i + 2];
        out.push_back(kDigits[(group >> 18) & 63]);
        out.push_back(kDigits[(group >> 12) & 63]);
        out.push_back(i + 1 < N ? kDigits[(group >> 6) & 63] : '=');
        out.push_back(i + 2 < N ? kDigits[group & 63] : '=');
    }
    return out;
}

std::string lower(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return out;
}

std::string_view trim(std::string_view text) {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) text.remove_prefix(1);
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) text.remove_suffix(1);
    return text;
}

// Whether a comma-separated header names `token` (in lower case).
bool lists_token(std::string_view header, std::string_view token) {
    while (true) {
        const size_t comma = header.find(',');
        if (lower(trim(header.substr(0, comma))) == token) return true;
        if (comma == std::string_view::npos) return false;
        header.remove_prefix(comma + 1);
    }
}

std::string_view without_port(std::string_view host) { return host.substr(0, host.find(':')); }

bool is_ipv4(std::string_view text) {
    for (int part = 0; part < 4; ++part) {
        unsigned value = 0;
        const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
        const auto digits = static_cast<size_t>(parsed.ptr - text.data());
        if (parsed.ec != std::errc{} || digits > 3 || value > 255) return false;
        text.remove_prefix(digits);
        if (part == 3) return text.empty();
        if (text.empty() || text.front() != '.') return false;
        text.remove_prefix(1);
    }
    return false;
}

void append_frame(std::string* out, Opcode opcode, std::string_view payload) {
    out->push_back(static_cast<char>(0x80u | opcode));
    const uint64_t size = payload.size();
    int length_bytes = 0;
    if (size < 126) {
        out->push_back(static_cast<char>(size));
    } else if (size <= 0xffff) {
        out->push_back(126);
        length_bytes = 2;
    } else {
        out->push_back(127);
        length_bytes = 8;
    }
    for (int i = length_bytes - 1; i >= 0; --i) out->push_back(static_cast<char>((size >> (8 * i)) & 0xffu));
    out->append(payload);
}

}  // namespace

WebSocketRequest read_websocket_request(std::string_view bytes) {
    WebSocketRequest request;
    const size_t end = bytes.substr(0, kMaxRequestBytes).find("\r\n\r\n");
    if (end == std::string_view::npos) {
        if (bytes.size() >= kMaxRequestBytes) request.status = WebSocketRequest::Status::NotWebSocket;
        return request;
    }
    request.status = WebSocketRequest::Status::NotWebSocket;
    request.size = end + 4;

    std::string_view rest = bytes.substr(0, end);
    const auto next_line = [&rest] {
        const size_t eol = rest.find("\r\n");
        const std::string_view line = rest.substr(0, eol);
        rest.remove_prefix(eol == std::string_view::npos ? rest.size() : eol + 2);
        return line;
    };
    const std::string_view first = next_line();
    if (!first.starts_with("GET /") || !first.ends_with(" HTTP/1.1")) return request;
    bool upgrade = false, connection = false, version = false;
    while (!rest.empty()) {
        const std::string_view line = next_line();
        const size_t colon = line.find(':');
        if (colon == std::string_view::npos) return request;
        const std::string name = lower(line.substr(0, colon));
        const std::string_view value = trim(line.substr(colon + 1));
        if (name == "upgrade") upgrade = lists_token(value, "websocket");
        else if (name == "connection") connection = lists_token(value, "upgrade");
        else if (name == "sec-websocket-version") version = value == "13";
        else if (name == "sec-websocket-key") request.key = value;
        else if (name == "host") request.host = value;
        else if (name == "origin") request.origin = value;
    }
    // The key is 16 bytes in base64.
    if (upgrade && connection && version && request.key.size() == 24) request.status = WebSocketRequest::Status::Valid;
    return request;
}

std::string make_websocket_accept(const WebSocketRequest& request) {
    return "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: " +
           base64(sha1(request.key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11")) + "\r\n\r\n";
}

std::string make_http_refusal(std::string_view status) {
    const std::string body = "This is a Pocket Lab room, not a web page.\n";
    return "HTTP/1.1 " + std::string(status) + "\r\nContent-Type: text/plain\r\nContent-Length: " +
           std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
}

bool is_websocket_origin_allowed(const WebSocketRequest& request, const std::vector<std::string>& allowed) {
    if (request.origin.empty()) return false;
    if (std::find(allowed.begin(), allowed.end(), request.origin) != allowed.end()) return true;
    constexpr std::string_view kHttp = "http://";
    std::string_view page = request.origin;
    if (!page.starts_with(kHttp)) return false;
    page = without_port(page.substr(kHttp.size()));
    return page == "localhost" || page == "127.0.0.1" || (is_ipv4(page) && page == without_port(request.host));
}

void append_websocket_message(std::string* out, std::string_view message) { append_frame(out, kBinary, message); }

void append_websocket_close(std::string* out, uint16_t code) {
    const char payload[2] = {static_cast<char>(code >> 8), static_cast<char>(code & 0xffu)};
    append_frame(out, kClose, {payload, sizeof(payload)});
}

bool WebSocketReader::read(std::string* bytes, std::vector<std::string>* messages, std::string* replies) {
    size_t pos = 0;
    const auto finish = [&](CloseCode code) {
        append_websocket_close(replies, code);
        bytes->clear();
        return false;
    };
    const auto byte_at = [&](size_t i) { return static_cast<uint8_t>((*bytes)[i]); };
    while (bytes->size() - pos >= 2) {
        const uint8_t head = byte_at(pos);
        const uint8_t opcode = head & 0x0fu;
        const bool last = (head & 0x80u) != 0;
        const bool control = opcode >= kClose;
        // Browsers mask every frame, and use no extension bits unasked.
        if ((head & 0x70u) || !(byte_at(pos + 1) & 0x80u)) return finish(kProtocolError);
        uint64_t size = byte_at(pos + 1) & 0x7fu;
        if (control && (size > 125 || !last)) return finish(kProtocolError);
        size_t header = 2;
        if (size >= 126) {
            const size_t length_bytes = size == 126 ? 2 : 8;
            if (bytes->size() - pos < header + length_bytes) break;
            size = 0;
            for (size_t i = 0; i < length_bytes; ++i) size = (size << 8) | byte_at(pos + header + i);
            header += length_bytes;
        }
        if (size > max_message_ || (!control && message_.size() + size > max_message_)) return finish(kTooBig);
        if (bytes->size() - pos < header + 4 + size) break;
        const size_t mask = pos + header;
        const size_t start = mask + 4;
        std::string payload = bytes->substr(start, static_cast<size_t>(size));
        for (size_t i = 0; i < payload.size(); ++i) payload[i] = static_cast<char>(payload[i] ^ (*bytes)[mask + i % 4]);
        pos = start + payload.size();

        switch (opcode) {
            case kText:
            case kBinary:
            case kContinuation:
                if (in_message_ != (opcode == kContinuation)) return finish(kProtocolError);
                message_ += payload;
                in_message_ = !last;
                if (last) {
                    if (messages) messages->push_back(std::move(message_));
                    message_.clear();
                }
                break;
            case kClose: return finish(kNormal);
            case kPing: append_frame(replies, kPong, payload); break;
            case kPong: break;
            default: return finish(kProtocolError);
        }
    }
    bytes->erase(0, pos);
    return true;
}

}  // namespace pocket

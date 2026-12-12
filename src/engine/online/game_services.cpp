#include "engine/online/game_services.h"

#include <cmath>
#include <utility>

#include "engine/online/sha256.h"

namespace pocket {

bool has_enough_work(std::string_view challenge, uint64_t nonce, int difficulty) {
    if (difficulty <= 0) return true;
    if (difficulty > 256) return false;
    uint8_t nonce_bytes[8];
    for (int i = 0; i < 8; ++i) nonce_bytes[i] = static_cast<uint8_t>(nonce >> (56 - 8 * i));
    Sha256 sha;
    sha.update(challenge);
    sha.update(nonce_bytes, sizeof(nonce_bytes));
    const Sha256::Digest digest = sha.finish();

    int zeros = 0;
    for (const uint8_t byte : digest) {
        if (byte == 0) {
            zeros += 8;
            if (zeros >= difficulty) return true;
            continue;
        }
        for (int bit = 7; bit >= 0 && !(byte & (1u << bit)); --bit) ++zeros;
        break;
    }
    return zeros >= difficulty;
}

bool solve_challenge(std::string_view challenge, int difficulty, uint64_t* nonce,
                     const std::atomic<bool>* cancel) {
    for (uint64_t candidate = 0;; ++candidate) {
        if ((candidate & 0xFFF) == 0 && cancel && cancel->load()) return false;
        if (has_enough_work(challenge, candidate, difficulty)) {
            *nonce = candidate;
            return true;
        }
    }
}

bool is_allowed_service_url(std::string_view url) {
    if (url.rfind("https://", 0) == 0) return url.size() > 8;
    return url.rfind("http://127.0.0.1:", 0) == 0 || url.rfind("http://localhost:", 0) == 0;
}

GameServicesClient::GameServicesClient(HttpTransport& transport, std::string base_url)
    : transport_(transport), base_url_(std::move(base_url)) {}

ServiceResult GameServicesClient::call(const char* method, const char* path, const std::string& body,
                                       const std::string& access_token, int expected_status,
                                       JsonValue* reply) {
    ServiceResult result;
    if (!is_allowed_service_url(base_url_)) {
        result.message = "the service address is not HTTPS";
        return result;
    }
    HttpRequest request;
    request.method = method;
    request.url = base_url_ + path;
    request.headers.push_back("Accept: application/json");
    if (!body.empty()) request.headers.push_back("Content-Type: application/json");
    if (!access_token.empty()) request.headers.push_back("Authorization: Bearer " + access_token);
    request.body = body;

    const HttpResponse response = transport_.send(request);
    result.status = response.status;
    if (response.status == 0) {
        result.message = response.error.empty() ? "no response" : response.error;
        return result;
    }

    JsonValue json;
    const bool parsed = parse_json(response.body, &json) && json.is_object();
    if (response.status != expected_status) {
        if (parsed) {
            if (const JsonValue* error = json.get("error")) {
                result.code = error->get_string("code");
                result.message = error->get_string("message");
            }
        }
        if (result.message.empty()) {
            result.message = response.status == 429 ? "the service is busy or paused"
                                                    : "unexpected reply " + std::to_string(response.status);
        }
        return result;
    }
    if (!parsed) {
        result.message = "the reply was not understood";
        return result;
    }
    *reply = std::move(json);
    result.ok = true;
    return result;
}

ServiceResult GameServicesClient::get_challenge(Challenge* out) {
    JsonValue reply;
    ServiceResult result = call("GET", "/v1/challenges", "", "", 200, &reply);
    if (!result.ok) return result;
    out->value = reply.get_string("challenge");
    const double difficulty = reply.get_number("difficulty", -1);
    if (out->value.empty() || out->value.size() > 512 || difficulty < 0 || difficulty > 32 ||
        std::floor(difficulty) != difficulty) {
        result.ok = false;
        result.message = "the challenge was not understood";
        return result;
    }
    out->difficulty = static_cast<int>(difficulty);
    return result;
}

ServiceResult GameServicesClient::create_player(const std::string& challenge, uint64_t nonce,
                                                NewPlayer* out) {
    const std::string body =
        "{\"challenge\":" + quote_json(challenge) + ",\"nonce\":" + std::to_string(nonce) + "}";
    JsonValue reply;
    ServiceResult result = call("POST", "/v1/players", body, "", 201, &reply);
    if (!result.ok) return result;
    out->player_id = reply.get_string("player_id");
    out->display_name = reply.get_string("display_name");
    out->refresh_token = reply.get_string("refresh_token");
    out->access_token = reply.get_string("access_token");
    if (out->player_id.empty() || out->refresh_token.empty() || out->access_token.empty()) {
        result.ok = false;
        result.message = "the new player was not understood";
    }
    return result;
}

ServiceResult GameServicesClient::create_session(const std::string& refresh_token,
                                                 std::string* access_token) {
    const std::string body = "{\"refresh_token\":" + quote_json(refresh_token) + "}";
    JsonValue reply;
    ServiceResult result = call("POST", "/v1/sessions", body, "", 200, &reply);
    if (!result.ok) return result;
    *access_token = reply.get_string("access_token");
    if (access_token->empty()) {
        result.ok = false;
        result.message = "the session was not understood";
    }
    return result;
}

ServiceResult GameServicesClient::get_me(const std::string& access_token, Profile* out) {
    JsonValue reply;
    ServiceResult result = call("GET", "/v1/me", "", access_token, 200, &reply);
    if (!result.ok) return result;
    out->player_id = reply.get_string("player_id");
    out->display_name = reply.get_string("display_name");
    if (out->player_id.empty()) {
        result.ok = false;
        result.message = "the profile was not understood";
    }
    return result;
}

}  // namespace pocket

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

bool is_local_service_url(std::string_view url) {
    return url == "http://127.0.0.1" || url == "http://localhost" ||
           url.rfind("http://127.0.0.1:", 0) == 0 || url.rfind("http://localhost:", 0) == 0;
}

bool is_allowed_service_url(std::string_view url) {
    if (url.rfind("https://", 0) == 0) return url.size() > 8;
    return is_local_service_url(url);
}

GameServicesClient::GameServicesClient(HttpTransport& transport, std::string base_url)
    : transport_(transport), base_url_(std::move(base_url)) {}

ServiceResult GameServicesClient::call(const char* method, const std::string& path,
                                       const std::string& body, const std::string& access_token,
                                       int expected_status, JsonValue* reply) {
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

    if (response.status == expected_status && (expected_status == 204 || reply == nullptr)) {
        result.ok = true;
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

namespace {

bool read_score(const JsonValue* value, int64_t& score) {
    constexpr double kMaxExactInteger = 9007199254740991.0;
    if (!value || value->kind != JsonValue::Kind::Number ||
        !(std::fabs(value->number) <= kMaxExactInteger) || std::floor(value->number) != value->number) {
        return false;
    }
    score = static_cast<int64_t>(value->number);
    return true;
}

}  // namespace

std::string encode_ranked_run(const RankedRun& run) {
    std::string text = "{\"board\":" + quote_json(run.board) + ",\"ruleset\":" + quote_json(run.ruleset) +
                       ",\"score\":" + std::to_string(run.score);
    if (!run.finished_at.empty()) text += ",\"finished_at\":" + quote_json(run.finished_at);
    return text + "}";
}

bool decode_ranked_run(const JsonValue& value, RankedRun& run) {
    run.board = value.get_string("board");
    run.ruleset = value.get_string("ruleset");
    run.finished_at = value.get_string("finished_at");
    return !run.board.empty() && run.board.size() <= 64 &&
           !run.ruleset.empty() && run.ruleset.size() <= 32 && run.finished_at.size() <= 32 &&
           read_score(value.get("score"), run.score);
}

ServiceResult GameServicesClient::post_result(const std::string& access_token, const RankedRun& run,
                                              OnlineBest* out) {
    JsonValue reply;
    ServiceResult result = call("POST", "/v1/results", encode_ranked_run(run), access_token, 200, &reply);
    if (!result.ok) return result;
    const JsonValue* improved = reply.get("improved");
    const JsonValue* rank = reply.get("rank");
    int64_t position = 0;
    int64_t best_score = 0;
    if (!improved || improved->kind != JsonValue::Kind::Bool || !rank ||
        (rank->kind != JsonValue::Kind::Null && (!read_score(rank, position) ||
                                                position < 1 || position > 100)) ||
        !read_score(reply.get("best_score"), best_score)) {
        result.ok = false;
        result.message = "the posted result was not understood";
        return result;
    }
    *out = {improved->boolean, best_score, static_cast<int>(position)};
    return result;
}

std::string url_encode(std::string_view text) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(text.size());
    for (const unsigned char ch : text) {
        const bool unreserved = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                                (ch >= '0' && ch <= '9') || ch == '-' || ch == '_' || ch == '.' ||
                                ch == '~';
        if (unreserved) {
            out.push_back(static_cast<char>(ch));
        } else {
            out.push_back('%');
            out.push_back(kHex[ch >> 4]);
            out.push_back(kHex[ch & 0x0F]);
        }
    }
    return out;
}

namespace {

bool read_optional_int(const JsonValue& obj, std::string_view key, int min_v, int max_v, int* out) {
    const JsonValue* v = obj.get(key);
    if (!v || v->kind == JsonValue::Kind::Null) return true;
    int64_t n = 0;
    if (!read_score(v, n) || n < min_v || n > max_v) return false;
    *out = static_cast<int>(n);
    return true;
}

bool parse_registration(const JsonValue& reply, ServerRegistration* out) {
    ServerRegistration reg;
    reg.server_id = reply.get_string("server_id");
    reg.service = reply.get_string("service");
    reg.reach = reply.get_string("reach");
    reg.lan_address = reply.get_string("lan_address");
    reg.wan_address = reply.get_string("wan_address");
    reg.expires_at = reply.get_string("expires_at");
    if (reg.server_id.empty() || reg.service.empty() || reg.reach.empty() ||
        !read_optional_int(reply, "port", 0, 65535, &reg.port) ||
        !read_optional_int(reply, "wan_port", 0, 65535, &reg.wan_port) ||
        !read_optional_int(reply, "refresh_after", 1, 3600, &reg.refresh_after)) {
        return false;
    }
    *out = std::move(reg);
    return true;
}

}  // namespace

ServiceResult GameServicesClient::register_server(const std::string& access_token,
                                                  const ServerRegistrationRequest& req,
                                                  ServerRegistration* out) {
    std::string body = "{\"service\":" + quote_json(req.service) + ",\"address\":" +
                       quote_json(req.address) + ",\"port\":" + std::to_string(req.port);
    if (req.wan_port > 0) body += ",\"wan_port\":" + std::to_string(req.wan_port);
    if (!req.display_name.empty()) body += ",\"display_name\":" + quote_json(req.display_name);
    body += ",\"players\":" + std::to_string(req.players) +
            ",\"max_players\":" + std::to_string(req.max_players);
    if (!req.region.empty()) body += ",\"region\":" + quote_json(req.region);
    body += "}";

    JsonValue reply;
    ServiceResult result = call("POST", "/v1/servers", body, access_token, 200, &reply);
    if (!result.ok) return result;
    if (!parse_registration(reply, out)) {
        result.ok = false;
        result.message = "the server registration was not understood";
    }
    return result;
}

ServiceResult GameServicesClient::set_server_wan_port(const std::string& access_token,
                                                      const std::string& server_id, int port,
                                                      ServerRegistration* out) {
    const std::string path = "/v1/servers/" + url_encode(server_id) + "/wan-port";
    const std::string body = "{\"port\":" + std::to_string(port) + "}";
    JsonValue reply;
    ServiceResult result = call("PUT", path, body, access_token, 200, &reply);
    if (!result.ok) return result;
    if (!parse_registration(reply, out)) {
        result.ok = false;
        result.message = "the server registration was not understood";
    }
    return result;
}

ServiceResult GameServicesClient::clear_server_wan_port(const std::string& access_token,
                                                        const std::string& server_id,
                                                        ServerRegistration* out) {
    const std::string path = "/v1/servers/" + url_encode(server_id) + "/wan-port";
    JsonValue reply;
    ServiceResult result = call("DELETE", path, "", access_token, 200, &reply);
    if (!result.ok) return result;
    if (!parse_registration(reply, out)) {
        result.ok = false;
        result.message = "the server registration was not understood";
    }
    return result;
}

ServiceResult GameServicesClient::delete_server(const std::string& access_token,
                                                const std::string& server_id) {
    const std::string path = "/v1/servers/" + url_encode(server_id);
    return call("DELETE", path, "", access_token, 204, nullptr);
}

ServiceResult GameServicesClient::search_servers(const std::string& access_token,
                                                 const ServerSearchQuery& query,
                                                 std::vector<ServerListing>* out) {
    std::string path = "/v1/servers?service=" + url_encode(query.service);
    if (!query.region.empty()) path += "&region=" + url_encode(query.region);
    if (query.has_space) path += "&has_space=true";
    if (!query.query.empty()) path += "&q=" + url_encode(query.query);

    JsonValue reply;
    ServiceResult result = call("GET", path, "", access_token, 200, &reply);
    if (!result.ok) return result;

    const JsonValue* arr = reply.get("servers");
    if (!arr || arr->kind != JsonValue::Kind::Array) {
        result.ok = false;
        result.message = "the server list was not understood";
        return result;
    }

    std::vector<ServerListing> parsed;
    parsed.reserve(arr->items.size());
    for (const JsonValue& item : arr->items) {
        if (!item.is_object()) {
            result.ok = false;
            result.message = "a server entry was not understood";
            return result;
        }
        ServerListing s;
        s.server_id = item.get_string("server_id");
        s.display_name = item.get_string("display_name");
        s.address = item.get_string("address");
        s.reach = item.get_string("reach");
        s.region = item.get_string("region");
        if (s.server_id.empty() || s.address.empty() || s.reach.empty() ||
            !read_optional_int(item, "port", 1, 65535, &s.port) || s.port <= 0 ||
            !read_optional_int(item, "players", 0, 10000, &s.players) ||
            !read_optional_int(item, "max_players", 0, 10000, &s.max_players)) {
            result.ok = false;
            result.message = "a server entry was not understood";
            return result;
        }
        parsed.push_back(std::move(s));
    }
    *out = std::move(parsed);
    return result;
}

}  // namespace pocket

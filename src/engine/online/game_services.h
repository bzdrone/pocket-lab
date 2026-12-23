#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "engine/online/http.h"
#include "engine/online/json.h"
#include "engine/task.h"

namespace pocket {

// Client for the game services backend's login and result APIs. Each call is one request, awaited: with
// a blocking transport it runs to its end where it is started, so start it off the game thread.

// Why a call failed, in a form the Online screen can show.
struct ServiceResult {
    bool ok = false;
    int status = 0;    // HTTP status; 0 if no response arrived
    std::string code;  // the service's error code, such as "invalid_refresh_token"
    std::string message;
};

struct Challenge {
    std::string value;
    int difficulty = 0;
};

struct NewPlayer {
    std::string player_id;
    std::string display_name;
    std::string refresh_token;
    std::string access_token;
};

struct Profile {
    std::string player_id;
    std::string display_name;
};

struct RankedRun {
    std::string board;
    std::string ruleset;
    int64_t score = 0;
    std::string finished_at;  // RFC 3339, or empty for unknown
};

struct OnlineBest {
    bool improved = false;
    int64_t score = 0;
    int rank = 0;  // 0 if the best is outside the public top 100
};

inline constexpr std::array<std::string_view, 10> kServerRegions = {
    "", "na-west", "na-east", "sa", "eu", "me", "af", "as-east", "as-south", "oc",
};

struct ServerRegistrationRequest {
    std::string service;
    std::string address;
    int port = 0;
    int wan_port = 0;  // 0 = omitted (preserve existing on heartbeat)
    std::string display_name;
    int players = 0;
    int max_players = 0;
    std::string region;
};

struct ServerRegistration {
    std::string server_id;
    std::string service;
    std::string reach;  // "lan", "wan", or "lan+wan"
    std::string lan_address;
    int port = 0;
    std::string wan_address;
    int wan_port = 0;
    std::string expires_at;
    int refresh_after = 30;
};

struct ServerSearchQuery {
    std::string service;
    std::string region;
    bool has_space = false;
    std::string query;
};

struct ServerListing {
    std::string server_id;
    std::string display_name;
    std::string address;
    int port = 0;
    std::string reach;  // "lan" or "wan"
    int players = 0;
    int max_players = 0;
    std::string region;
};

// Percent-encodes a query parameter value or path segment.
std::string url_encode(std::string_view text);

// Shared by the outbox file and the request; do not serialize credentials.
std::string encode_ranked_run(const RankedRun& run);
bool decode_ranked_run(const JsonValue& value, RankedRun& run);

// Proof of work: SHA-256(challenge || nonce as 8 big-endian bytes) must
// start with at least `difficulty` zero bits.
bool has_enough_work(std::string_view challenge, uint64_t nonce, int difficulty);
// The smallest nonce that solves the challenge, the same one the service's
// own solver finds. Returns false if `cancel` was set first.
bool solve_challenge(std::string_view challenge, int difficulty, uint64_t* nonce,
                     const std::atomic<bool>* cancel);
// Looks at `tries` nonces from *nonce on. True if *nonce now solves the
// challenge; otherwise it is the next one to try.
bool search_nonce(std::string_view challenge, int difficulty, uint64_t* nonce, uint64_t tries);

// True for http:// on this machine (the service's local test server).
bool is_local_service_url(std::string_view url);

// True for https:// addresses, and http:// on this machine (the service's
// local test server).
bool is_allowed_service_url(std::string_view url);

class GameServicesClient {
public:
    // `base_url` has no trailing slash, for example "https://api.example".
    GameServicesClient(HttpTransport& transport, std::string base_url);

    Task<ServiceResult> get_challenge(Challenge* out);
    Task<ServiceResult> create_player(std::string challenge, uint64_t nonce, NewPlayer* out);
    Task<ServiceResult> create_session(std::string refresh_token, std::string* access_token);
    Task<ServiceResult> get_me(std::string access_token, Profile* out);
    Task<ServiceResult> post_result(std::string access_token, RankedRun run, OnlineBest* out);
    Task<ServiceResult> register_server(std::string access_token, ServerRegistrationRequest req,
                                        ServerRegistration* out);
    Task<ServiceResult> set_server_wan_port(std::string access_token, std::string server_id, int port,
                                            ServerRegistration* out);
    Task<ServiceResult> clear_server_wan_port(std::string access_token, std::string server_id,
                                              ServerRegistration* out);
    Task<ServiceResult> delete_server(std::string access_token, std::string server_id);
    Task<ServiceResult> search_servers(std::string access_token, ServerSearchQuery query,
                                       std::vector<ServerListing>* out);

private:
    Task<ServiceResult> call(const char* method, std::string path, std::string body, std::string access_token,
                             int expected_status, JsonValue* reply);

    HttpTransport& transport_;
    std::string base_url_;
};

}  // namespace pocket

#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <string_view>

#include "engine/online/http.h"
#include "engine/online/json.h"

namespace pocket {

// Client for the game services backend's guest login API. Each call is one blocking request, made
// through the transport; call them off the game thread.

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

// Proof of work: SHA-256(challenge || nonce as 8 big-endian bytes) must
// start with at least `difficulty` zero bits.
bool has_enough_work(std::string_view challenge, uint64_t nonce, int difficulty);
// The smallest nonce that solves the challenge, the same one the service's
// own solver finds. Returns false if `cancel` was set first.
bool solve_challenge(std::string_view challenge, int difficulty, uint64_t* nonce,
                     const std::atomic<bool>* cancel);

// True for https:// addresses, and http:// on this machine (the service's
// local test server).
bool is_allowed_service_url(std::string_view url);

class GameServicesClient {
public:
    // `base_url` has no trailing slash, for example "https://api.example".
    GameServicesClient(HttpTransport& transport, std::string base_url);

    ServiceResult get_challenge(Challenge* out);
    ServiceResult create_player(const std::string& challenge, uint64_t nonce, NewPlayer* out);
    ServiceResult create_session(const std::string& refresh_token, std::string* access_token);
    ServiceResult get_me(const std::string& access_token, Profile* out);

private:
    ServiceResult call(const char* method, const char* path, const std::string& body,
                       const std::string& access_token, int expected_status, JsonValue* reply);

    HttpTransport& transport_;
    std::string base_url_;
};

}  // namespace pocket

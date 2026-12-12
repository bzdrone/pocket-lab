#include "engine/online/online_account.h"

#include <filesystem>
#include <utility>

#include "engine/online/game_services.h"

namespace pocket {

namespace {

// A short message for the screen. Never includes a token.
std::string describe_failure(const ServiceResult& result) {
    if (result.status == 0) return "could not reach the service";
    if (result.status == 429) return "the service is busy or paused; try later";
    if (result.status == 401) return "the sign-in was not accepted";
    if (!result.code.empty()) return result.code;
    return result.message;
}

}  // namespace

OnlineAccount::OnlineAccount(HttpTransport* transport, std::string credential_path)
    : transport_(transport), credential_path_(std::move(credential_path)) {
    const std::filesystem::path folder = std::filesystem::path(credential_path_).parent_path();
    handheld_path_ = (folder / "handheld" / "online-credential").string();
}

OnlineAccount::~OnlineAccount() {
    cancel_ = true;
    if (worker_.joinable()) worker_.join();
}

void OnlineAccount::load() {
    Credential saved;
    const bool found = read_credential(credential_path_, &saved);
    std::lock_guard<std::mutex> lock(mutex_);
    if (state_ == State::Working) return;
    if (found) {
        credential_ = saved;
        state_ = State::SignedIn;
    } else {
        credential_ = Credential{};
        state_ = State::SignedOut;
    }
}

OnlineAccount::State OnlineAccount::get_state() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return state_;
}

std::string OnlineAccount::get_display_name() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return state_ == State::SignedOut ? std::string() : credential_.display_name;
}

std::string OnlineAccount::get_service_url() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return credential_.service_url;
}

std::string OnlineAccount::get_status_message() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return status_;
}

void OnlineAccount::start(void (OnlineAccount::*job)(std::string), std::string arg) {
    if (worker_.joinable()) worker_.join();
    worker_ = std::thread(job, this, std::move(arg));
}

void OnlineAccount::sign_in_as_guest(const std::string& service_url) {
    if (!transport_) return;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (state_ != State::SignedOut) return;
        if (!is_allowed_service_url(service_url)) {
            status_ = "the service address is not HTTPS";
            return;
        }
        state_ = State::Working;
        status_ = "signing in";
    }
    start(&OnlineAccount::run_sign_in, service_url);
}

void OnlineAccount::check_sign_in() {
    if (!transport_) return;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (state_ != State::SignedIn) return;
        state_ = State::Working;
        status_ = "checking sign-in";
    }
    start(&OnlineAccount::run_check, std::string());
}

void OnlineAccount::sign_out() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (state_ != State::SignedIn) return;
    if (!delete_credential(credential_path_)) {
        status_ = "could not delete the saved sign-in";
        return;
    }
    credential_ = Credential{};
    state_ = State::SignedOut;
    status_ = delete_credential(handheld_path_) ? "signed out on this device"
                                                : "signed out; could not delete the handheld copy";
}

void OnlineAccount::prepare_handheld() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (state_ != State::SignedIn) return;
    status_ = write_credential(handheld_path_, credential_) ? "handheld copy ready: run pl copy-login"
                                                            : "could not write the handheld copy";
}

void OnlineAccount::wait() {
    if (worker_.joinable()) worker_.join();
}

void OnlineAccount::finish(State state, const std::string& message) {
    std::lock_guard<std::mutex> lock(mutex_);
    state_ = state;
    status_ = message;
}

void OnlineAccount::run_sign_in(std::string service_url) {
    GameServicesClient client(*transport_, service_url);
    // The service may raise the difficulty between the challenge and the
    // answer; one retry with a fresh challenge covers that.
    for (int attempt = 0; attempt < 2; ++attempt) {
        Challenge challenge;
        ServiceResult result = client.get_challenge(&challenge);
        if (!result.ok) return finish(State::SignedOut, describe_failure(result));
        {
            std::lock_guard<std::mutex> lock(mutex_);
            status_ = "solving the sign-up puzzle";
        }
        uint64_t nonce = 0;
        if (!solve_challenge(challenge.value, challenge.difficulty, &nonce, &cancel_)) {
            return finish(State::SignedOut, "cancelled");
        }
        NewPlayer player;
        result = client.create_player(challenge.value, nonce, &player);
        if (!result.ok && result.code == "difficulty_raised" && attempt == 0) continue;
        if (!result.ok) return finish(State::SignedOut, describe_failure(result));

        Credential credential{service_url, player.player_id, player.display_name, player.refresh_token};
        if (!write_credential(credential_path_, credential)) {
            // The guest exists on the service but this device could not
            // keep it; it is lost, so say so rather than pretend.
            return finish(State::SignedOut, "could not save the sign-in on this device");
        }
        std::lock_guard<std::mutex> lock(mutex_);
        credential_ = credential;
        state_ = State::SignedIn;
        status_ = "signed in";
        return;
    }
    finish(State::SignedOut, "the service kept raising the difficulty; try later");
}

void OnlineAccount::run_check(std::string /*unused*/) {
    Credential credential;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        credential = credential_;
    }
    GameServicesClient client(*transport_, credential.service_url);
    std::string access_token;
    ServiceResult result = client.create_session(credential.refresh_token, &access_token);
    if (!result.ok) {
        // Even a rejected token stays saved: signing out is the player's
        // choice, and a paused or unreachable service is not a rejection.
        return finish(State::SignedIn, describe_failure(result));
    }
    Profile profile;
    result = client.get_me(access_token, &profile);
    if (!result.ok) return finish(State::SignedIn, describe_failure(result));

    if (profile.display_name != credential.display_name && !profile.display_name.empty()) {
        credential.display_name = profile.display_name;
        write_credential(credential_path_, credential);
    }
    std::lock_guard<std::mutex> lock(mutex_);
    credential_ = credential;
    state_ = State::SignedIn;
    status_ = "signed in and checked";
}

}  // namespace pocket

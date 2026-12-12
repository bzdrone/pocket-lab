#pragma once

#include <atomic>
#include <mutex>
#include <string>
#include <thread>

#include "engine/online/credential.h"
#include "engine/online/http.h"

namespace pocket {

// The installation's one account, shared by every game (docs/ONLINE.md).
// Games only read it: is_signed_in() and get_display_name(). The Online
// screen signs in and out. Requests run on a worker thread, so no call
// here blocks a frame; the getters are safe to call every frame.
//
// Signed out, it makes no requests at all (ON1). Loading a saved
// credential makes none either: "signed in" means a credential is saved,
// whether or not the service is reachable right now.
class OnlineAccount {
public:
    enum class State {
        SignedOut,
        Working,  // signing in or checking; see get_status_message()
        SignedIn,
    };

    // `transport` may be null in builds that cannot reach the service yet
    // (the handheld); a saved credential still counts as signed in.
    OnlineAccount(HttpTransport* transport, std::string credential_path);
    ~OnlineAccount();
    OnlineAccount(const OnlineAccount&) = delete;
    OnlineAccount& operator=(const OnlineAccount&) = delete;

    // Reads the saved credential, if any. No requests.
    void load();

    State get_state() const;
    bool is_signed_in() const { return get_state() == State::SignedIn; }
    bool is_busy() const { return get_state() == State::Working; }
    bool has_transport() const { return transport_ != nullptr; }
    std::string get_display_name() const;
    // The service the saved credential belongs to, or "".
    std::string get_service_url() const;
    // The last result or progress, in a few words; "" if none.
    std::string get_status_message() const;

    // Creates a guest player on `service_url` and saves its credential.
    // Ignored if busy, already signed in, or without a transport.
    void sign_in_as_guest(const std::string& service_url);
    // Exchanges the saved refresh token for an access token and re-reads
    // the display name. Ignored unless signed in with a transport.
    void check_sign_in();
    // Forgets the saved credential on this device. The guest still exists
    // on the service; without the file it cannot be recovered.
    void sign_out();

    // Waits for any request in progress (tests).
    void wait();

private:
    void start(void (OnlineAccount::*job)(std::string), std::string arg);
    void run_sign_in(std::string service_url);
    void run_check(std::string unused);
    void finish(State state, const std::string& message);

    HttpTransport* transport_;
    std::string credential_path_;

    mutable std::mutex mutex_;
    State state_ = State::SignedOut;
    Credential credential_;
    std::string status_;

    std::thread worker_;
    std::atomic<bool> cancel_{false};
};

}  // namespace pocket

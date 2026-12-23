#pragma once

#include <atomic>
#include <coroutine>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "engine/online/credential.h"
#include "engine/online/game_services.h"
#include "engine/task.h"

namespace pocket {

class Recording;
class RecordingSlot;

// The installation's one account, shared by every game (docs/ONLINE.md).
// The Online screen signs in and out; authenticated features can use the
// account without seeing its tokens. Requests are made one job at a time and
// never block a frame; the getters are safe to call every frame.
//
// A job is a coroutine. With a blocking transport it runs on a worker
// thread. In a browser, which has neither, it runs on the main thread a
// piece at a time, going on in sync() when a response has come.
//
// Signed out, it makes no requests at all (ON1). Loading a saved
// credential makes none either: "signed in" means a credential is saved,
// whether or not the service is reachable right now.
//
// The main thread sees a view of the account that changes only in sync(),
// once a frame, and in its own calls. A session recording records the view
// as sync() takes it up; playback reads it back and starts no requests, so
// what the game sees is the same. Tokens are never part of the view.
struct OnlineIdentity {
    std::string service_url;
    std::string player_id;
    bool operator==(const OnlineIdentity&) const = default;
};

struct ResultPostReply {
    ServiceResult result;
    OnlineBest best;
};

struct ServerOpReply {
    enum class Kind { Search, Register, SetWanPort, ClearWanPort, Delete };
    Kind kind = Kind::Search;
    ServiceResult result;
    ServerRegistration registration;
    std::vector<ServerListing> listings;
};

class OnlineAccount {
public:
    enum class State {
        SignedOut,
        Working,  // signing in or checking; see get_status_message()
        SignedIn,
    };

    // `transport` may be null in builds that cannot reach the service yet
    // (the handheld); a saved credential still counts as signed in.
    OnlineAccount(HttpTransport* transport, std::unique_ptr<CredentialStore> store,
                  const RecordingSlot* recording = nullptr);
    OnlineAccount(HttpTransport* transport, std::string credential_path,
                  const RecordingSlot* recording = nullptr)
        : OnlineAccount(transport, std::make_unique<FileCredentialStore>(std::move(credential_path)), recording) {}
    ~OnlineAccount();
    OnlineAccount(const OnlineAccount&) = delete;
    OnlineAccount& operator=(const OnlineAccount&) = delete;

    // Reads the saved credential, if any. No requests.
    void load();

    State get_state() const;
    bool is_signed_in() const { return get_state() == State::SignedIn; }
    bool is_busy() const { return get_state() == State::Working; }
    bool has_transport() const { return view_.has_transport; }
    std::optional<OnlineIdentity> get_identity() const;
    bool is_posting_result() const;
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

    // The result reporter is the sole caller; at most one post is in flight.
    // Refuses if the active account is not the one that finished the run.
    bool start_result_post(const OnlineIdentity& owner, const RankedRun& run);
    std::optional<ResultPostReply> take_result_post_reply();

    // Server browser operations share the same worker thread so HttpTransport
    // stays single-threaded and tokens stay inside OnlineAccount.
    bool is_server_op_in_flight() const;
    bool start_server_search(const OnlineIdentity& owner, const ServerSearchQuery& query);
    bool start_server_register(const OnlineIdentity& owner, const ServerRegistrationRequest& req);
    bool start_server_set_wan_port(const OnlineIdentity& owner, const std::string& server_id, int port);
    bool start_server_clear_wan_port(const OnlineIdentity& owner, const std::string& server_id);
    bool start_server_delete(const OnlineIdentity& owner, const std::string& server_id);
    std::optional<ServerOpReply> take_server_op_reply();

    // Takes up what the job in progress has finished. Call once a frame.
    void sync();
    // Waits for any request in progress, then syncs. In a browser, only syncs.
    void wait();
    // Cancels and waits for any request in progress and drops replies no one
    // has taken, for when the game's online nodes are about to go away.
    void settle();

private:
    struct View {
        State state = State::SignedOut;
        std::string status;
        std::string service_url;
        std::string player_id;
        std::string display_name;
        bool has_transport = false;
        bool posting_result = false;
        bool server_op_in_flight = false;
        std::optional<ResultPostReply> result_post_reply;
        std::optional<ServerOpReply> server_op_reply;
    };

    struct PendingServerOp {
        ServerOpReply::Kind kind = ServerOpReply::Kind::Search;
        ServerSearchQuery search;
        ServerRegistrationRequest reg;
        std::string server_id;
        int wan_port = 0;
    };

    struct Done {};
    using Job = Task<Done>;
    // Awaited by a job on the main thread to go on in the next sync().
    struct NextSync {
        OnlineAccount& account;
        bool await_ready() const { return false; }
        void await_suspend(std::coroutine_handle<> job) { account.resume_in_sync_ = job; }
        void await_resume() const {}
    };

    void start(Job job);
    void stop();
    bool is_threaded() const { return !transport_ || transport_->is_blocking(); }
    bool start_server_op(const OnlineIdentity& owner, PendingServerOp op);
    Job run_sign_in(std::string service_url);
    Job run_check(Credential credential);
    Job run_result_post(Credential credential, std::string access_token, RankedRun run);
    Job run_server_op(Credential credential, std::string access_token, PendingServerOp op);
    Task<ServiceResult> run_server_request(GameServicesClient& client, std::string access_token,
                                           const PendingServerOp& op, ServerOpReply& reply);
    Task<bool> solve(Challenge challenge, uint64_t* nonce);
    void finish(State state, const std::string& message);
    bool replaying() const;
    Recording* recording() const;
    static bool record_view(Recording& recording, View& view);

    HttpTransport* transport_;
    std::unique_ptr<CredentialStore> store_;
    const RecordingSlot* slot_;
    uint32_t recorded_generation_ = 0;
    View view_;  // the main thread's view

    // Shared with the job.
    mutable std::mutex mutex_;
    State state_ = State::SignedOut;
    Credential credential_;
    std::string access_token_;  // never saved or exposed to games
    std::string status_;
    bool posting_result_ = false;
    std::optional<ResultPostReply> result_post_reply_;
    bool server_op_in_flight_ = false;
    std::optional<ServerOpReply> server_op_reply_;

    std::thread worker_;
    std::optional<Job> job_;  // on the main thread
    std::coroutine_handle<> resume_in_sync_;
    std::atomic<bool> cancel_{false};
};

}  // namespace pocket

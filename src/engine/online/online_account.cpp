#include "engine/online/online_account.h"

#include <utility>

#include "engine/online/game_services.h"
#include "engine/recording.h"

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

OnlineAccount::OnlineAccount(HttpTransport* transport, std::string credential_path,
                             const RecordingSlot* recording)
    : transport_(transport), credential_path_(std::move(credential_path)), slot_(recording) {
    view_.has_transport = transport_ != nullptr;
}

OnlineAccount::~OnlineAccount() {
    cancel_ = true;
    if (worker_.joinable()) worker_.join();
}

bool OnlineAccount::replaying() const { return slot_ && slot_->is_replaying(); }

Recording* OnlineAccount::recording() const { return slot_ ? slot_->get() : nullptr; }

void OnlineAccount::load() {
    if (view_.state == State::Working || view_.posting_result || view_.server_op_in_flight) return;
    Credential saved;
    uint8_t found = 0;
    if (!replaying()) found = read_credential(credential_path_, &saved);
    if (Recording* r = recording()) {
        // The saved sign-in without its refresh token, which only the worker uses.
        const bool ok = record_value(*r, found) && record_string(*r, saved.service_url, 4096) &&
                        record_string(*r, saved.player_id, 4096) && record_string(*r, saved.display_name, 4096);
        if (!ok && r->is_replaying()) found = 0;
    }
    if (!found) saved = Credential{};
    const State state = found ? State::SignedIn : State::SignedOut;
    if (!replaying()) {
        std::lock_guard<std::mutex> lock(mutex_);
        access_token_.clear();
        credential_ = saved;
        state_ = state;
    }
    view_.state = state;
    view_.service_url = saved.service_url;
    view_.player_id = saved.player_id;
    view_.display_name = saved.display_name;
}

OnlineAccount::State OnlineAccount::get_state() const { return view_.state; }

std::optional<OnlineIdentity> OnlineAccount::get_identity() const {
    if (view_.player_id.empty()) return std::nullopt;
    return OnlineIdentity{view_.service_url, view_.player_id};
}

bool OnlineAccount::is_posting_result() const { return view_.posting_result; }

std::string OnlineAccount::get_display_name() const {
    return view_.state == State::SignedOut ? std::string() : view_.display_name;
}

std::string OnlineAccount::get_service_url() const { return view_.service_url; }

std::string OnlineAccount::get_status_message() const { return view_.status; }

void OnlineAccount::start(void (OnlineAccount::*job)(std::string), std::string arg) {
    if (replaying()) return;
    if (worker_.joinable()) worker_.join();
    worker_ = std::thread(job, this, std::move(arg));
}

void OnlineAccount::sign_in_as_guest(const std::string& service_url) {
    if (!view_.has_transport || view_.state != State::SignedOut) return;
    const bool allowed = is_allowed_service_url(service_url);
    view_.status = allowed ? "signing in" : "the service address is not HTTPS";
    if (allowed) view_.state = State::Working;
    if (!replaying()) {
        std::lock_guard<std::mutex> lock(mutex_);
        status_ = view_.status;
        state_ = view_.state;
    }
    if (allowed) start(&OnlineAccount::run_sign_in, service_url);
}

void OnlineAccount::check_sign_in() {
    if (!view_.has_transport || view_.state != State::SignedIn || view_.posting_result ||
        view_.server_op_in_flight) {
        return;
    }
    view_.state = State::Working;
    view_.status = "checking sign-in";
    if (!replaying()) {
        std::lock_guard<std::mutex> lock(mutex_);
        state_ = view_.state;
        status_ = view_.status;
    }
    start(&OnlineAccount::run_check, std::string());
}

void OnlineAccount::sign_out() {
    if (view_.state != State::SignedIn || view_.posting_result || view_.server_op_in_flight) return;
    uint8_t deleted = !replaying() && delete_credential(credential_path_);
    if (Recording* r = recording()) {
        if (!record_value(*r, deleted) && r->is_replaying()) deleted = 0;
    }
    if (deleted) {
        view_.state = State::SignedOut;
        view_.service_url.clear();
        view_.player_id.clear();
        view_.display_name.clear();
    }
    view_.status = deleted ? "signed out on this device" : "could not delete the saved sign-in";
    if (replaying()) return;
    std::lock_guard<std::mutex> lock(mutex_);
    status_ = view_.status;
    if (!deleted) return;
    credential_ = Credential{};
    access_token_.clear();
    state_ = State::SignedOut;
}

bool OnlineAccount::start_result_post(const OnlineIdentity& owner, const RankedRun& run) {
    if (!view_.has_transport || view_.state != State::SignedIn || view_.posting_result ||
        view_.server_op_in_flight || view_.result_post_reply || owner.service_url != view_.service_url ||
        owner.player_id != view_.player_id) {
        return false;
    }
    view_.posting_result = true;
    if (replaying()) return true;
    Credential credential;
    std::string access_token;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        credential = credential_;
        access_token = access_token_;
        posting_result_ = true;
    }
    if (worker_.joinable()) worker_.join();
    worker_ = std::thread(&OnlineAccount::run_result_post, this, std::move(credential),
                          std::move(access_token), run);
    return true;
}

std::optional<ResultPostReply> OnlineAccount::take_result_post_reply() {
    return std::exchange(view_.result_post_reply, std::nullopt);
}

bool OnlineAccount::is_server_op_in_flight() const { return view_.server_op_in_flight; }

bool OnlineAccount::start_server_op(const OnlineIdentity& owner, PendingServerOp op) {
    if (!view_.has_transport || view_.state != State::SignedIn || view_.posting_result ||
        view_.server_op_in_flight || view_.server_op_reply || owner.service_url != view_.service_url ||
        owner.player_id != view_.player_id) {
        return false;
    }
    view_.server_op_in_flight = true;
    if (replaying()) return true;
    Credential credential;
    std::string access_token;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        credential = credential_;
        access_token = access_token_;
        server_op_in_flight_ = true;
    }
    if (worker_.joinable()) worker_.join();
    worker_ = std::thread(&OnlineAccount::run_server_op, this, std::move(credential),
                          std::move(access_token), std::move(op));
    return true;
}

bool OnlineAccount::start_server_search(const OnlineIdentity& owner, const ServerSearchQuery& query) {
    PendingServerOp op;
    op.kind = ServerOpReply::Kind::Search;
    op.search = query;
    return start_server_op(owner, std::move(op));
}

bool OnlineAccount::start_server_register(const OnlineIdentity& owner,
                                          const ServerRegistrationRequest& req) {
    PendingServerOp op;
    op.kind = ServerOpReply::Kind::Register;
    op.reg = req;
    return start_server_op(owner, std::move(op));
}

bool OnlineAccount::start_server_set_wan_port(const OnlineIdentity& owner,
                                              const std::string& server_id, int port) {
    PendingServerOp op;
    op.kind = ServerOpReply::Kind::SetWanPort;
    op.server_id = server_id;
    op.wan_port = port;
    return start_server_op(owner, std::move(op));
}

bool OnlineAccount::start_server_clear_wan_port(const OnlineIdentity& owner,
                                                const std::string& server_id) {
    PendingServerOp op;
    op.kind = ServerOpReply::Kind::ClearWanPort;
    op.server_id = server_id;
    return start_server_op(owner, std::move(op));
}

bool OnlineAccount::start_server_delete(const OnlineIdentity& owner, const std::string& server_id) {
    PendingServerOp op;
    op.kind = ServerOpReply::Kind::Delete;
    op.server_id = server_id;
    return start_server_op(owner, std::move(op));
}

std::optional<ServerOpReply> OnlineAccount::take_server_op_reply() {
    return std::exchange(view_.server_op_reply, std::nullopt);
}

void OnlineAccount::sync() {
    Recording* r = recording();
    const bool fresh = slot_ && slot_->get_generation() != recorded_generation_;
    if (slot_) recorded_generation_ = slot_->get_generation();
    if (r && r->is_replaying()) {
        uint8_t changed = 0;
        if (record_value(*r, changed) && changed) record_view(*r, view_);
        return;
    }
    View next;
    bool took = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        next.state = state_;
        next.status = status_;
        next.service_url = credential_.service_url;
        next.player_id = credential_.player_id;
        next.display_name = credential_.display_name;
        next.posting_result = posting_result_;
        next.server_op_in_flight = server_op_in_flight_;
        if (result_post_reply_) {
            view_.result_post_reply = std::exchange(result_post_reply_, std::nullopt);
            took = true;
        }
        if (server_op_reply_) {
            view_.server_op_reply = std::exchange(server_op_reply_, std::nullopt);
            took = true;
        }
    }
    next.has_transport = transport_ != nullptr;
    next.result_post_reply = std::move(view_.result_post_reply);
    next.server_op_reply = std::move(view_.server_op_reply);
    uint8_t changed = took || fresh || next.state != view_.state || next.status != view_.status ||
                      next.service_url != view_.service_url || next.player_id != view_.player_id ||
                      next.display_name != view_.display_name || next.has_transport != view_.has_transport ||
                      next.posting_result != view_.posting_result ||
                      next.server_op_in_flight != view_.server_op_in_flight;
    view_ = std::move(next);
    if (r && record_value(*r, changed) && changed) record_view(*r, view_);
}

bool OnlineAccount::record_view(Recording& r, View& view) {
    constexpr size_t kText = 64u * 1024u;
    bool ok = true;
    auto text = [&](std::string& v) { ok = ok && record_string(r, v, kText); };
    auto flag = [&](bool& v) {
        uint8_t x = v;
        ok = ok && record_value(r, x);
        v = x != 0;
    };
    auto number = [&](int& v) {
        int32_t x = v;
        ok = ok && record_value(r, x);
        v = x;
    };
    auto result = [&](ServiceResult& v) {
        flag(v.ok);
        number(v.status);
        text(v.code);
        text(v.message);
    };
    uint8_t state = static_cast<uint8_t>(view.state);
    ok = record_value(r, state);
    if (state > static_cast<uint8_t>(State::SignedIn)) return r.fail("invalid recorded sign-in state");
    view.state = static_cast<State>(state);
    text(view.status);
    text(view.service_url);
    text(view.player_id);
    text(view.display_name);
    flag(view.has_transport);
    flag(view.posting_result);
    flag(view.server_op_in_flight);

    bool post = view.result_post_reply.has_value();
    flag(post);
    if (post) {
        if (!view.result_post_reply) view.result_post_reply.emplace();
        auto& reply = *view.result_post_reply;
        result(reply.result);
        flag(reply.best.improved);
        ok = ok && record_value(r, reply.best.score);
        number(reply.best.rank);
    } else {
        view.result_post_reply.reset();
    }

    bool server = view.server_op_reply.has_value();
    flag(server);
    if (!server) {
        view.server_op_reply.reset();
        return ok;
    }
    if (!view.server_op_reply) view.server_op_reply.emplace();
    auto& reply = *view.server_op_reply;
    uint8_t kind = static_cast<uint8_t>(reply.kind);
    ok = ok && record_value(r, kind);
    if (kind > static_cast<uint8_t>(ServerOpReply::Kind::Delete)) return r.fail("invalid recorded server reply");
    reply.kind = static_cast<ServerOpReply::Kind>(kind);
    result(reply.result);
    auto& reg = reply.registration;
    text(reg.server_id);
    text(reg.service);
    text(reg.reach);
    text(reg.lan_address);
    number(reg.port);
    text(reg.wan_address);
    number(reg.wan_port);
    text(reg.expires_at);
    number(reg.refresh_after);
    uint32_t count = static_cast<uint32_t>(reply.listings.size());
    ok = ok && record_value(r, count);
    if (count > 1000) return r.fail("invalid recorded server list");
    reply.listings.resize(count);
    for (auto& listing : reply.listings) {
        text(listing.server_id);
        text(listing.display_name);
        text(listing.address);
        number(listing.port);
        text(listing.reach);
        number(listing.players);
        number(listing.max_players);
        text(listing.region);
    }
    return ok;
}

void OnlineAccount::wait() {
    if (worker_.joinable()) worker_.join();
    sync();
}

void OnlineAccount::settle() {
    cancel_ = true;
    if (worker_.joinable()) worker_.join();
    cancel_ = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        result_post_reply_.reset();
        server_op_reply_.reset();
    }
    sync();
    view_.result_post_reply.reset();
    view_.server_op_reply.reset();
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
        access_token_ = std::move(player.access_token);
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
    access_token_ = std::move(access_token);
    state_ = State::SignedIn;
    status_ = "signed in and checked";
}

void OnlineAccount::run_result_post(Credential credential, std::string access_token, RankedRun run) {
    GameServicesClient client(*transport_, credential.service_url);
    ResultPostReply reply;
    auto post = [&]() {
        if (access_token.empty() && !cancel_.load()) {
            reply.result = client.create_session(credential.refresh_token, &access_token);
            if (!reply.result.ok) return;
        }
        if (!cancel_.load()) {
            reply.result = client.post_result(access_token, run, &reply.best);
        } else {
            reply.result = {};
        }
    };
    post();
    if (reply.result.status == 401 && !access_token.empty()) {
        access_token.clear();
        post();  // refresh and retry once on an expired bearer token
        if (reply.result.status == 401) access_token.clear();
    }

    std::lock_guard<std::mutex> lock(mutex_);
    access_token_ = std::move(access_token);
    result_post_reply_ = std::move(reply);
    posting_result_ = false;
}

void OnlineAccount::run_server_op(Credential credential, std::string access_token, PendingServerOp op) {
    GameServicesClient client(*transport_, credential.service_url);
    ServerOpReply reply;
    reply.kind = op.kind;
    auto run_once = [&]() {
        if (access_token.empty() && !cancel_.load()) {
            reply.result = client.create_session(credential.refresh_token, &access_token);
            if (!reply.result.ok) return;
        }
        if (cancel_.load()) {
            reply.result = {};
            return;
        }
        switch (op.kind) {
            case ServerOpReply::Kind::Search:
                reply.result = client.search_servers(access_token, op.search, &reply.listings);
                break;
            case ServerOpReply::Kind::Register:
                reply.result = client.register_server(access_token, op.reg, &reply.registration);
                break;
            case ServerOpReply::Kind::SetWanPort:
                reply.result =
                    client.set_server_wan_port(access_token, op.server_id, op.wan_port, &reply.registration);
                break;
            case ServerOpReply::Kind::ClearWanPort:
                reply.result =
                    client.clear_server_wan_port(access_token, op.server_id, &reply.registration);
                break;
            case ServerOpReply::Kind::Delete:
                reply.result = client.delete_server(access_token, op.server_id);
                break;
        }
    };
    run_once();
    if (reply.result.status == 401 && !access_token.empty()) {
        access_token.clear();
        run_once();
        if (reply.result.status == 401) access_token.clear();
    }

    std::lock_guard<std::mutex> lock(mutex_);
    access_token_ = std::move(access_token);
    server_op_reply_ = std::move(reply);
    server_op_in_flight_ = false;
}

}  // namespace pocket

#include "engine/online/server_session.h"

#include <algorithm>
#include <utility>

namespace pocket {
namespace {

constexpr double kMinDirtyInterval = 3.0;
constexpr double kFirstRetrySeconds = 10.0;
constexpr double kMaxRetrySeconds = 30.0;
constexpr size_t kMaxDisplayName = 48;

std::string make_room_name(std::string_view player_name) {
    std::string clean;
    clean.reserve(kMaxDisplayName);
    for (const char ch : player_name) {
        if (ch >= 0x20 && ch <= 0x7e) clean.push_back(ch);
    }
    while (!clean.empty() && clean.front() == ' ') clean.erase(clean.begin());
    while (!clean.empty() && clean.back() == ' ') clean.pop_back();

    std::string out = clean.empty() ? std::string("Pocket Lab Room") : (clean + " Room");
    if (out.size() > kMaxDisplayName) out.resize(kMaxDisplayName);
    while (!out.empty() && out.back() == ' ') out.pop_back();
    if (out.empty()) return "Pocket Lab Room";
    return out;
}

std::string describe_server_error(const ServiceResult& result) {
    if (result.status == 0) return "could not reach the service";
    if (result.status == 429) return "service busy or paused; retrying";
    if (result.status == 503 && result.code == "servers_unavailable") return "server browser not enabled on service";
    if (!result.code.empty()) return result.code;
    return result.message;
}

bool is_permanent_host_error(const ServiceResult& result) {
    return result.status == 400 || result.status == 403 || result.status == 404 || result.status == 409;
}

size_t find_region_index(std::string_view region) {
    for (size_t i = 0; i < kServerRegions.size(); ++i) {
        if (kServerRegions[i] == region) return i;
    }
    return 0;
}

}  // namespace

ServerSession::ServerSession(OnlineAccount& account, LocalIpProvider* local_ip)
    : Node("ServerSession"), account_(account), local_ip_(local_ip) {
    process_mode = ProcessMode::Always;
}

bool ServerSession::can_use() const {
    return account_.is_signed_in() && account_.has_transport();
}

void ServerSession::set_default_service(std::string service) {
    if (service.empty()) return;
    default_service_ = std::move(service);
    filter_.service = default_service_;
}

void ServerSession::set_default_port(int port) {
    if (port >= 1 && port <= 65535) default_port_ = port;
}

void ServerSession::set_default_wan_port(int port) {
    if (port >= 0 && port <= 65535) preferred_wan_port_ = port;
}

void ServerSession::refresh_servers() {
    sync_account();
    if (!can_use()) {
        status_message_ = "sign in with network to browse";
        return;
    }
    refresh_requested_ = true;
}

void ServerSession::cycle_filter_region(int step) {
    sync_account();
    const int n = static_cast<int>(kServerRegions.size());
    const int cur = static_cast<int>(find_region_index(filter_.region));
    const int next = ((cur + step) % n + n) % n;
    filter_.region = std::string(kServerRegions[static_cast<size_t>(next)]);
    if (can_use() && mode_ == Mode::Idle) refresh_requested_ = true;
}

void ServerSession::toggle_filter_has_space() {
    sync_account();
    filter_.has_space = !filter_.has_space;
    if (can_use() && mode_ == Mode::Idle) refresh_requested_ = true;
}

void ServerSession::set_search_query(std::string q) {
    sync_account();
    filter_.query = std::move(q);
    if (can_use() && mode_ == Mode::Idle) refresh_requested_ = true;
}

void ServerSession::start_hosting(int max_players) {
    sync_account();
    if (!can_use() || !owner_) {
        status_message_ = "sign in with network to host";
        return;
    }
    const std::string ip = local_ip_ ? local_ip_->detect_local_ipv4(account_.get_service_url()) : std::string();
    if (ip.empty()) {
        status_message_ = "could not detect local IPv4 address";
        return;
    }
    if (mode_ == Mode::Hosting && registered_) return;

    config_ = ServerRegistrationRequest{};
    config_.service = default_service_;
    config_.address = ip;
    config_.port = default_port_;
    config_.wan_port = preferred_wan_port_;
    config_.display_name = make_room_name(account_.get_display_name());
    config_.max_players = max_players > 0 ? std::clamp(max_players, 1, 10000) : 0;
    config_.players = 1;
    if (config_.max_players > 0 && config_.players > config_.max_players) {
        config_.players = config_.max_players;
    }
    config_.region.clear();

    mode_ = Mode::Hosting;
    registered_ = false;
    registration_ = ServerRegistration{};
    heartbeat_left_ = 0;
    dirty_cooldown_ = 0;
    dirty_ = false;
    retry_left_ = 0;
    retry_delay_ = kFirstRetrySeconds;
    pending_wan_op_ = WanOp::None;
    pending_delete_ = false;
    pending_delete_id_.clear();
    status_message_ = "registering server...";
}

void ServerSession::toggle_hosted_wan_port() {
    if (mode_ != Mode::Hosting || !registered_ || registration_.server_id.empty()) return;
    if (registration_.reach == "wan" && registration_.lan_address.empty()) {
        status_message_ = "already direct WAN";
        return;
    }
    pending_wan_op_ = registration_.wan_port > 0 ? WanOp::Disable : WanOp::Enable;
    status_message_ = pending_wan_op_ == WanOp::Enable ? "enabling WAN port..." : "clearing WAN port...";
}

void ServerSession::cycle_hosted_region(int step) {
    if (mode_ != Mode::Hosting) return;
    const int n = static_cast<int>(kServerRegions.size());
    const int cur = static_cast<int>(find_region_index(config_.region));
    const int next = ((cur + step) % n + n) % n;
    config_.region = std::string(kServerRegions[static_cast<size_t>(next)]);
    dirty_ = true;
}

void ServerSession::adjust_hosted_players(int delta) {
    if (mode_ != Mode::Hosting) return;
    const int upper = config_.max_players > 0 ? config_.max_players : 10000;
    const int next = std::clamp(config_.players + delta, 0, upper);
    if (next == config_.players) return;
    config_.players = next;
    dirty_ = true;
}

void ServerSession::stop_hosting() {
    if (mode_ != Mode::Hosting) return;
    if (registered_ && !registration_.server_id.empty()) {
        pending_delete_ = true;
        pending_delete_id_ = registration_.server_id;
        status_message_ = "stopping server...";
    } else {
        status_message_ = "stopped hosting";
    }
    mode_ = Mode::Idle;
    registered_ = false;
    registration_ = ServerRegistration{};
    dirty_ = false;
    pending_wan_op_ = WanOp::None;
    if (can_use()) refresh_requested_ = true;
}

bool ServerSession::join_server(size_t index) {
    if (index >= listings_.size()) return false;
    if (mode_ == Mode::Hosting) stop_hosting();
    joined_ = listings_[index];
    mode_ = Mode::Joined;
    status_message_ = "joined " + (joined_.display_name.empty() ? joined_.address : joined_.display_name);
    return true;
}

void ServerSession::leave_server() {
    if (mode_ != Mode::Joined) return;
    joined_ = ServerListing{};
    mode_ = Mode::Idle;
    status_message_ = "left session";
    if (can_use()) refresh_requested_ = true;
}

void ServerSession::pump(double elapsed) {
    heartbeat_left_ = std::max(0.0, heartbeat_left_ - elapsed);
    dirty_cooldown_ = std::max(0.0, dirty_cooldown_ - elapsed);
    retry_left_ = std::max(0.0, retry_left_ - elapsed);

    sync_account();
    if (!owner_ || !account_.has_transport() || in_flight_) return;

    if (pending_delete_ && !pending_delete_id_.empty()) {
        if (account_.start_server_delete(*owner_, pending_delete_id_)) in_flight_ = true;
        return;
    }

    if (mode_ == Mode::Hosting) {
        if (registered_ && pending_wan_op_ != WanOp::None && !registration_.server_id.empty()) {
            const bool started = pending_wan_op_ == WanOp::Enable
                                     ? account_.start_server_set_wan_port(
                                           *owner_, registration_.server_id,
                                           preferred_wan_port_ > 0 ? preferred_wan_port_ : config_.port)
                                     : account_.start_server_clear_wan_port(*owner_, registration_.server_id);
            if (started) in_flight_ = true;
            return;
        }
        if (!registered_) {
            if (retry_left_ <= 0 && account_.start_server_register(*owner_, config_)) {
                in_flight_ = true;
            }
            return;
        }
        const bool due_heartbeat = heartbeat_left_ <= 0;
        const bool due_dirty = dirty_ && dirty_cooldown_ <= 0;
        if (due_heartbeat || due_dirty) {
            ServerRegistrationRequest hb = config_;
            // Omit wan_port on heartbeats so PUT/DELETE /wan-port changes stay intact.
            hb.wan_port = 0;
            if (account_.start_server_register(*owner_, hb)) in_flight_ = true;
        }
        return;
    }

    if (mode_ == Mode::Idle && refresh_requested_) {
        if (account_.start_server_search(*owner_, filter_)) {
            refresh_requested_ = false;
            in_flight_ = true;
        }
    }
}

void ServerSession::shutdown() {
    if (in_flight_ || account_.is_server_op_in_flight()) {
        account_.wait();
        sync_account();
    }
    if (!owner_ || !account_.has_transport()) return;
    std::string id_to_delete;
    if (pending_delete_ && !pending_delete_id_.empty()) {
        id_to_delete = pending_delete_id_;
    } else if (mode_ == Mode::Hosting && registered_ && !registration_.server_id.empty()) {
        id_to_delete = registration_.server_id;
    }
    if (!id_to_delete.empty() && account_.start_server_delete(*owner_, id_to_delete)) {
        account_.wait();
        (void)account_.take_server_op_reply();
    }
    clear_session_state();
}

void ServerSession::sync_account() {
    if (in_flight_) {
        if (auto reply = account_.take_server_op_reply()) handle_reply(*reply);
        else return;
    }
    auto active = account_.get_identity();
    if (active == owner_) return;
    owner_ = std::move(active);
    clear_session_state();
}

void ServerSession::clear_session_state() {
    mode_ = Mode::Idle;
    in_flight_ = false;
    status_message_.clear();
    config_ = ServerRegistrationRequest{};
    registered_ = false;
    registration_ = ServerRegistration{};
    heartbeat_left_ = 0;
    dirty_cooldown_ = 0;
    dirty_ = false;
    retry_left_ = 0;
    retry_delay_ = kFirstRetrySeconds;
    pending_wan_op_ = WanOp::None;
    pending_delete_ = false;
    pending_delete_id_.clear();
    listings_.clear();
    has_searched_ = false;
    refresh_requested_ = false;
    joined_ = ServerListing{};
}

void ServerSession::handle_reply(ServerOpReply& reply) {
    in_flight_ = false;
    switch (reply.kind) {
        case ServerOpReply::Kind::Register:
            if (reply.result.ok) {
                registered_ = true;
                registration_ = std::move(reply.registration);
                dirty_ = false;
                dirty_cooldown_ = kMinDirtyInterval;
                heartbeat_left_ = static_cast<double>(std::max(1, registration_.refresh_after));
                retry_delay_ = kFirstRetrySeconds;
                retry_left_ = 0;
                status_message_ = "registered (" + registration_.reach + ")";
            } else {
                const std::string err = describe_server_error(reply.result);
                if (!registered_ && is_permanent_host_error(reply.result)) {
                    mode_ = Mode::Idle;
                    status_message_ = err;
                } else {
                    retry_left_ = retry_delay_;
                    retry_delay_ = std::min(retry_delay_ * 2.0, kMaxRetrySeconds);
                    if (registered_) heartbeat_left_ = retry_left_;
                    status_message_ = err;
                }
            }
            break;

        case ServerOpReply::Kind::SetWanPort:
        case ServerOpReply::Kind::ClearWanPort:
            pending_wan_op_ = WanOp::None;
            if (reply.result.ok) {
                registration_ = std::move(reply.registration);
                status_message_ = "reach: " + registration_.reach;
            } else {
                if (reply.result.status == 404 && reply.result.code == "server_not_found") {
                    registered_ = false;
                    retry_left_ = 0;
                }
                status_message_ = describe_server_error(reply.result);
            }
            break;

        case ServerOpReply::Kind::Delete:
            pending_delete_ = false;
            pending_delete_id_.clear();
            if (!reply.result.ok) {
                status_message_ = describe_server_error(reply.result);
            } else if (mode_ == Mode::Idle && !refresh_requested_) {
                status_message_ = "server removed";
            }
            break;

        case ServerOpReply::Kind::Search:
            has_searched_ = true;
            if (reply.result.ok) {
                listings_ = std::move(reply.listings);
                status_message_ =
                    std::to_string(listings_.size()) + (listings_.size() == 1 ? " server" : " servers");
            } else {
                status_message_ = describe_server_error(reply.result);
            }
            break;
    }
}

}  // namespace pocket

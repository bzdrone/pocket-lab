#include "engine/online/server_session.h"

#include <algorithm>
#include <utility>

#include "engine/online/json.h"
#include "engine/scene_tree.h"

namespace pocket {
namespace {

constexpr double kMinDirtyInterval = 3.0;
constexpr double kFirstRetrySeconds = 10.0;
constexpr double kMaxRetrySeconds = 30.0;
constexpr double kHelloTimeoutSeconds = 5.0;
constexpr size_t kMaxDisplayName = 48;
constexpr char kGameFrameTag = '\x01';
constexpr size_t kMaxPendingGameFrames = 256;

std::string make_hello_json(const std::string& player_id, const std::string& display_name) {
    return "{\"type\":\"hello\",\"player_id\":" + quote_json(player_id) +
           ",\"display_name\":" + quote_json(display_name) + "}";
}

std::string make_reject_json(const std::string& reason) {
    return "{\"type\":\"reject\",\"reason\":" + quote_json(reason) + "}";
}

bool is_lobby_scene(std::string_view path) {
    if (path.empty()) return true;
    const size_t slash = path.find_last_of("/\\");
    const std::string_view base = slash == std::string_view::npos ? path : path.substr(slash + 1);
    return base == "menu.scene" || base == "online.scene" ||
           base == "servers.scene" || base == "room.scene";
}

bool is_safe_res_scene(std::string_view path) {
    constexpr std::string_view kPrefix = "res://scenes/";
    constexpr std::string_view kSuffix = ".scene";
    if (path.size() <= kPrefix.size() + kSuffix.size()) return false;
    if (path.compare(0, kPrefix.size(), kPrefix) != 0) return false;
    if (path.compare(path.size() - kSuffix.size(), kSuffix.size(), kSuffix) != 0) return false;
    if (path.find("..") != std::string_view::npos) return false;
    if (path.find('\\') != std::string_view::npos) return false;
    return true;
}

std::string canonicalize_game_scene(std::string_view path) {
    if (is_lobby_scene(path)) return {};
    if (is_safe_res_scene(path)) return std::string(path);
    std::string normalized(path);
    for (char& c : normalized) {
        if (c == '\\') c = '/';
    }
    const size_t pos = normalized.find("/scenes/");
    if (pos == std::string::npos) return {};
    std::string candidate = "res://" + normalized.substr(pos + 1);
    return is_safe_res_scene(candidate) ? candidate : std::string();
}

std::string make_scene_json(uint64_t seq, const std::string& scene) {
    return "{\"type\":\"scene\",\"seq\":" + std::to_string(seq) +
           ",\"scene\":" + quote_json(scene) + "}";
}

// Names the scene the member was in, so that leaving one match late can't
// close the channel of the next.
std::string make_leave_match_json(uint64_t scene_seq) {
    return "{\"type\":\"leave_match\",\"scene_seq\":" + std::to_string(scene_seq) + "}";
}

std::string encode_roster_json(const std::string& room_name, int max_players,
                               const std::vector<RoomMember>& members,
                               const std::string& active_scene, uint64_t scene_seq) {
    std::string out = "{\"type\":\"roster\",\"room_name\":";
    out += quote_json(room_name);
    out += ",\"max_players\":";
    out += std::to_string(max_players);
    out += ",\"scene\":";
    out += quote_json(active_scene);
    out += ",\"scene_seq\":";
    out += std::to_string(scene_seq);
    out += ",\"members\":[";
    for (size_t i = 0; i < members.size(); ++i) {
        if (i > 0) out += ',';
        out += "{\"player_id\":";
        out += quote_json(members[i].player_id);
        out += ",\"display_name\":";
        out += quote_json(members[i].display_name);
        out += ",\"host\":";
        out += members[i].is_host ? "true" : "false";
        out += '}';
    }
    out += "]}";
    return out;
}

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

namespace detail {
struct GameChannelState {
    Connection* transport = nullptr;
    std::deque<std::string> incoming;
    bool transport_closed = false;
    bool client_closed = false;
    std::string close_notice;  // room message sent when this end closes
};
}  // namespace detail

namespace {

class GameSubConnection final : public Connection {
public:
    explicit GameSubConnection(std::shared_ptr<detail::GameChannelState> state)
        : state_(std::move(state)) {}

    ~GameSubConnection() override { close(); }

    State get_state() const override {
        if (!state_ || state_->client_closed) return State::Closed;
        const bool down = state_->transport_closed || !state_->transport ||
                          state_->transport->get_state() == State::Closed;
        if (down && state_->incoming.empty()) return State::Closed;
        return State::Connected;
    }

    bool send(std::string_view message, Delivery delivery) override {
        if (!state_ || state_->client_closed || state_->transport_closed || !state_->transport) {
            return false;
        }
        if (state_->transport->get_state() != State::Connected) return false;
        std::string framed;
        framed.reserve(1 + message.size());
        framed.push_back(kGameFrameTag);
        framed.append(message);
        return state_->transport->send(framed, delivery);
    }

    void poll(std::vector<std::string>* incoming) override {
        if (!state_ || state_->client_closed) return;
        while (!state_->incoming.empty()) {
            if (incoming) incoming->push_back(std::move(state_->incoming.front()));
            state_->incoming.pop_front();
        }
    }

    void close() override {
        if (!state_ || state_->client_closed) return;
        state_->client_closed = true;
        if (!state_->close_notice.empty() && state_->transport && state_->transport->is_connected()) {
            state_->transport->send(state_->close_notice, Delivery::Reliable);
        }
        state_->incoming.clear();
    }

private:
    std::shared_ptr<detail::GameChannelState> state_;
};

}  // namespace

ServerSession::ServerSession(OnlineAccount& account, LocalIpProvider* local_ip, ConnectionFactory* connections)
    : Node("ServerSession"), account_(account), local_ip_(local_ip), connections_(connections) {
    process_mode = ProcessMode::Always;
}

bool ServerSession::can_use() const {
    return account_.is_signed_in() && account_.has_transport();
}

bool ServerSession::is_room_connected() const {
    if (mode_ == Mode::Hosting) return true;
    if (mode_ == Mode::Joined) return room_connected_;
    return false;
}

int ServerSession::get_room_max_players() const {
    if (mode_ == Mode::Hosting) return config_.max_players;
    if (mode_ == Mode::Joined) return room_max_players_;
    return 0;
}

std::string ServerSession::get_room_name() const {
    if (mode_ == Mode::Hosting) return config_.display_name;
    if (mode_ == Mode::Joined) return room_name_;
    return {};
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
    if (mode_ == Mode::Joined) leave_server();

    std::unique_ptr<ConnectionListener> new_listener;
    if (connections_) {
        new_listener = connections_->listen(static_cast<uint16_t>(default_port_));
        if (!new_listener || !new_listener->is_open()) {
            status_message_ = "could not listen on port " + std::to_string(default_port_);
            return;
        }
    }
    close_room_connections(nullptr);
    listener_ = std::move(new_listener);

    config_ = ServerRegistrationRequest{};
    config_.service = default_service_;
    config_.address = ip;
    config_.port = default_port_;
    config_.wan_port = preferred_wan_port_;
    config_.display_name = make_room_name(host_room_name_.empty() ? account_.get_display_name() : host_room_name_);
    config_.max_players = max_players > 0 ? std::clamp(max_players, 1, 10000) : 0;
    config_.players = 1;
    if (config_.max_players > 0 && config_.players > config_.max_players) {
        config_.players = config_.max_players;
    }
    config_.region.clear();

    members_.clear();
    members_.push_back(RoomMember{owner_->player_id, account_.get_display_name(), true});
    room_name_ = config_.display_name;
    room_max_players_ = config_.max_players;
    room_connected_ = true;
    hello_sent_ = false;
    active_room_scene_.clear();
    room_scene_seq_ = 0;
    last_observed_scene_ = get_tree() ? get_tree()->get_current_scene_path() : std::string();
    pulled_scene_.clear();
    pending_scene_change_.clear();
    pending_join_match_peers_.clear();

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
    close_room_connections("closed");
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
    return index < listings_.size() && connect_to(listings_[index]);
}

bool ServerSession::join_as_guest(std::string player_id, std::string display_name, std::string address,
                                  uint16_t port) {
    if (account_.get_identity() || player_id.empty()) return false;
    guest_ = OnlineIdentity{"", std::move(player_id)};
    guest_name_ = std::move(display_name);
    sync_account();
    ServerListing room;
    room.address = std::move(address);
    room.port = port;
    room.reach = "direct";
    return connect_to(std::move(room));
}

bool ServerSession::connect_to(ServerListing room) {
    if (mode_ == Mode::Hosting) stop_hosting();
    if (mode_ == Mode::Joined) leave_server();
    joined_ = std::move(room);
    mode_ = Mode::Joined;
    room_name_ = joined_.display_name.empty() ? joined_.address : joined_.display_name;
    room_max_players_ = joined_.max_players;
    members_.clear();
    hello_sent_ = false;
    if (connections_) {
        client_conn_ = connections_->connect(joined_.address, static_cast<uint16_t>(joined_.port));
        if (!client_conn_ || client_conn_->get_state() == Connection::State::Closed) {
            client_conn_.reset();
            mode_ = Mode::Idle;
            room_connected_ = false;
            status_message_ = "could not connect to room";
            return false;
        }
        room_connected_ = false;
        status_message_ = "connecting to room...";
    } else {
        room_connected_ = true;
        status_message_ = "joined " + room_name_;
    }
    return true;
}

void ServerSession::leave_server() {
    if (mode_ != Mode::Joined) return;
    close_room_connections("leave");
    joined_ = ServerListing{};
    mode_ = Mode::Idle;
    status_message_ = "left room";
    if (can_use()) refresh_requested_ = true;
}

void ServerSession::pump(double elapsed) {
    heartbeat_left_ = std::max(0.0, heartbeat_left_ - elapsed);
    dirty_cooldown_ = std::max(0.0, dirty_cooldown_ - elapsed);
    retry_left_ = std::max(0.0, retry_left_ - elapsed);

    sync_account();
    if (!owner_) return;
    pump_room(elapsed);
    if (!account_.has_transport() || in_flight_) return;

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
    close_room_connections(mode_ == Mode::Hosting ? "closed" : "leave");
    if (in_flight_ || account_.is_server_op_in_flight()) {
        account_.wait();
        sync_account();
    }
    if (!owner_ || !account_.has_transport()) {
        clear_session_state();
        return;
    }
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

void ServerSession::pump_room(double elapsed) {
    if (mode_ == Mode::Hosting) {
        pump_host_room(elapsed);
    } else if (mode_ == Mode::Joined) {
        pump_client_room();
    }
}

void ServerSession::pump_host_room(double elapsed) {
    if (listener_ && listener_->is_open()) {
        while (auto incoming_conn = listener_->accept()) {
            RoomPeer peer;
            peer.conn = std::move(incoming_conn);
            peers_.push_back(std::move(peer));
        }
    }

    bool membership_changed = false;
    std::vector<std::string> messages;
    for (size_t i = 0; i < peers_.size(); ++i) {
        RoomPeer& peer = peers_[i];
        if (!peer.conn) continue;
        if (!peer.admitted) peer.unadmitted_seconds += elapsed;

        messages.clear();
        peer.conn->poll(&messages);
        for (const std::string& raw : messages) {
            if (!raw.empty() && raw[0] == kGameFrameTag) {
                if (peer.admitted) {
                    std::string payload = raw.substr(1);
                    if (peer.game_channel && !peer.game_channel->client_closed) {
                        peer.game_channel->incoming.push_back(std::move(payload));
                    } else if (peer.pending_game_inbox.size() < kMaxPendingGameFrames) {
                        peer.pending_game_inbox.push_back(std::move(payload));
                    }
                }
                continue;
            }
            JsonValue msg;
            if (!parse_json(raw, &msg) || !msg.is_object()) continue;
            const std::string type = msg.get_string("type");
            if (type == "hello" && !peer.admitted) {
                const std::string pid = msg.get_string("player_id");
                std::string pname = msg.get_string("display_name");
                if (pname.empty()) pname = "Player";
                if (pid.empty()) {
                    peer.conn->send(make_reject_json("missing player id"), Delivery::Reliable);
                    peer.conn->close();
                    break;
                }
                if (owner_ && pid == owner_->player_id) {
                    peer.conn->send(make_reject_json("already hosting this room"), Delivery::Reliable);
                    peer.conn->close();
                    break;
                }
                // Drop any older connection for the same player before checking room capacity.
                for (size_t j = 0; j < peers_.size(); ++j) {
                    if (j != i && peers_[j].admitted && peers_[j].player_id == pid) {
                        if (peers_[j].game_channel) {
                            peers_[j].game_channel->transport = nullptr;
                            peers_[j].game_channel->transport_closed = true;
                            peers_[j].game_channel.reset();
                        }
                        peers_[j].pending_game_inbox.clear();
                        if (peers_[j].conn) peers_[j].conn->close();
                        peers_[j].admitted = false;
                        membership_changed = true;
                    }
                }
                size_t active_others = 0;
                for (size_t j = 0; j < peers_.size(); ++j) {
                    if (j != i && peers_[j].admitted && peers_[j].conn &&
                        peers_[j].conn->get_state() != Connection::State::Closed) {
                        ++active_others;
                    }
                }
                if (config_.max_players > 0 && static_cast<int>(1 + active_others) >= config_.max_players) {
                    peer.conn->send(make_reject_json("room is full"), Delivery::Reliable);
                    peer.conn->close();
                    break;
                }
                peer.admitted = true;
                peer.player_id = pid;
                peer.display_name = pname;
                peer.out_of_match = !active_room_scene_.empty();
                membership_changed = true;
            } else if (type == "leave" && peer.admitted) {
                peer.conn->close();
                membership_changed = true;
                break;
            } else if (type == "leave_match" && peer.admitted) {
                if (msg.get_number("scene_seq", -1) != static_cast<double>(room_scene_seq_)) continue;
                peer.out_of_match = true;
                std::erase(pending_join_match_peers_, peer.player_id);
                peer.pending_game_inbox.clear();
                if (peer.game_channel) {
                    // The match still reads what was sent before leaving.
                    peer.game_channel->transport = nullptr;
                    peer.game_channel->transport_closed = true;
                    peer.game_channel.reset();
                }
            } else if (type == "join_match" && peer.admitted && !active_room_scene_.empty()) {
                peer.out_of_match = false;
                if (std::find(pending_join_match_peers_.begin(), pending_join_match_peers_.end(),
                              peer.player_id) == pending_join_match_peers_.end()) {
                    pending_join_match_peers_.push_back(peer.player_id);
                }
            }
        }

        if (!peer.admitted && peer.unadmitted_seconds >= kHelloTimeoutSeconds && peer.conn) {
            peer.conn->close();
        }
    }

    for (size_t i = peers_.size(); i-- > 0;) {
        auto& peer = peers_[i];
        if (!peer.conn || peer.conn->get_state() == Connection::State::Closed) {
            if (peer.game_channel) {
                peer.game_channel->transport = nullptr;
                peer.game_channel->transport_closed = true;
                peer.game_channel.reset();
            }
            peer.pending_game_inbox.clear();
            if (peer.admitted) membership_changed = true;
            peers_.erase(peers_.begin() + static_cast<std::ptrdiff_t>(i));
        }
    }

    if (membership_changed) rebuild_host_members_and_broadcast();

    if (SceneTree* tree = get_tree()) {
        const std::string& cur = tree->get_current_scene_path();
        if (!cur.empty() && cur != last_observed_scene_) {
            set_host_scene(cur);
        }
    }
}

void ServerSession::set_host_scene(std::string_view scene_path) {
    if (mode_ != Mode::Hosting) return;
    last_observed_scene_ = std::string(scene_path);
    const std::string canonical = canonicalize_game_scene(scene_path);
    if (canonical.empty()) {
        pending_join_match_peers_.clear();
        if (!active_room_scene_.empty()) {
            active_room_scene_.clear();
            ++room_scene_seq_;
            broadcast_room_scene();
        }
        return;
    }
    // Solo stays solo: don't broadcast or mark in-game when no peer is in the room.
    if (members_.size() < 2) return;
    if (canonical != active_room_scene_) {
        active_room_scene_ = canonical;
        ++room_scene_seq_;
        for (auto& peer : peers_) peer.out_of_match = false;  // the scene pulls everyone in
        broadcast_room_scene();
    }
}

std::string ServerSession::take_pending_scene_change() {
    std::string out = std::move(pending_scene_change_);
    pending_scene_change_.clear();
    return out;
}

bool ServerSession::request_join_match() {
    if (mode_ != Mode::Joined || !room_connected_ || active_room_scene_.empty() ||
        !client_conn_ || !client_conn_->is_connected()) {
        return false;
    }
    // Leave any match still open first, so the host sees the two in order.
    if (client_game_channel_ && !client_game_channel_->client_closed) {
        client_conn_->send(client_game_channel_->close_notice, Delivery::Reliable);
        client_game_channel_->transport = nullptr;
        client_game_channel_->transport_closed = true;
        client_game_channel_.reset();
    }
    if (!client_conn_->send("{\"type\":\"join_match\"}", Delivery::Reliable)) return false;
    client_pending_game_inbox_.clear();  // left over from an earlier channel
    match_expected_ = true;
    pulled_scene_ = active_room_scene_;
    pending_scene_change_ = active_room_scene_;
    apply_pending_scene_change();
    return true;
}

std::vector<std::string> ServerSession::take_join_match_requests() {
    std::vector<std::string> out = std::move(pending_join_match_peers_);
    pending_join_match_peers_.clear();
    return out;
}

bool ServerSession::release_scene_changes() {
    scene_hold_ = false;
    if (pending_scene_change_.empty()) return false;
    apply_pending_scene_change();
    return true;
}

void ServerSession::apply_pending_scene_change() {
    if (scene_hold_ || pending_scene_change_.empty()) return;
    if (SceneTree* tree = get_tree()) {
        tree->change_scene_to_file(pending_scene_change_);
        pending_scene_change_.clear();
    }
}

void ServerSession::broadcast_room_scene() {
    const std::string payload = make_scene_json(room_scene_seq_, active_room_scene_);
    for (auto& peer : peers_) {
        if (peer.admitted && peer.conn && peer.conn->get_state() != Connection::State::Closed) {
            peer.conn->send(payload, Delivery::Reliable);
        }
    }
}

std::unique_ptr<Connection> ServerSession::open_peer_game_connection(const std::string& player_id) {
    if (mode_ != Mode::Hosting) return nullptr;
    for (auto& peer : peers_) {
        if (!peer.admitted || peer.out_of_match || peer.player_id != player_id || !peer.conn ||
            peer.conn->get_state() == Connection::State::Closed) {
            continue;
        }
        if (peer.game_channel) {
            peer.game_channel->transport = nullptr;
            peer.game_channel->transport_closed = true;
            peer.game_channel.reset();
        }
        auto state = std::make_shared<detail::GameChannelState>();
        state->transport = peer.conn.get();
        state->incoming = std::move(peer.pending_game_inbox);
        peer.pending_game_inbox.clear();
        peer.game_channel = state;
        return std::make_unique<GameSubConnection>(std::move(state));
    }
    return nullptr;
}

std::unique_ptr<Connection> ServerSession::open_host_game_connection() {
    if (mode_ != Mode::Joined || !client_conn_ ||
        client_conn_->get_state() == Connection::State::Closed) {
        return nullptr;
    }
    if (client_game_channel_) {
        client_game_channel_->transport = nullptr;
        client_game_channel_->transport_closed = true;
        client_game_channel_.reset();
    }
    if (!match_expected_ && !active_room_scene_.empty()) {
        client_conn_->send("{\"type\":\"join_match\"}", Delivery::Reliable);
        client_pending_game_inbox_.clear();
    }
    match_expected_ = false;
    auto state = std::make_shared<detail::GameChannelState>();
    state->transport = client_conn_.get();
    state->close_notice = make_leave_match_json(room_scene_seq_);
    state->incoming = std::move(client_pending_game_inbox_);
    client_pending_game_inbox_.clear();
    client_game_channel_ = state;
    return std::make_unique<GameSubConnection>(std::move(state));
}

void ServerSession::pump_connections() {
    sync_account();
    if (!owner_) return;
    pump_room(0.0);
}

void ServerSession::pump_client_room() {
    if (!client_conn_) return;
    std::vector<std::string> messages;
    client_conn_->poll(&messages);

    if (client_conn_->is_connected() && !hello_sent_ && owner_) {
        client_conn_->send(make_hello_json(owner_->player_id, get_player_name()),
                           Delivery::Reliable);
        hello_sent_ = true;
        // Flush/check immediately in case the transport processes loopback synchronously.
        client_conn_->poll(&messages);
    }

    for (const std::string& raw : messages) {
        if (!raw.empty() && raw[0] == kGameFrameTag) {
            std::string payload = raw.substr(1);
            if (client_game_channel_ && !client_game_channel_->client_closed) {
                client_game_channel_->incoming.push_back(std::move(payload));
            } else if (client_pending_game_inbox_.size() < kMaxPendingGameFrames) {
                client_pending_game_inbox_.push_back(std::move(payload));
            }
            continue;
        }
        JsonValue msg;
        if (!parse_json(raw, &msg) || !msg.is_object()) continue;
        const std::string type = msg.get_string("type");
        if (type == "roster") {
            const std::string name = msg.get_string("room_name");
            if (!name.empty()) room_name_ = name;
            const double max_p = msg.get_number("max_players", -1);
            if (max_p >= 0) room_max_players_ = static_cast<int>(max_p);
            const std::string scene = msg.get_string("scene");
            if (scene.empty() || is_safe_res_scene(scene)) {
                const double seq = msg.get_number("scene_seq", -1);
                if (seq >= 0) {
                    const uint64_t u_seq = static_cast<uint64_t>(seq);
                    if (u_seq >= room_scene_seq_) {
                        room_scene_seq_ = u_seq;
                        active_room_scene_ = scene;
                    }
                }
            }
            const JsonValue* arr = msg.get("members");
            if (arr && arr->kind == JsonValue::Kind::Array) {
                std::vector<RoomMember> updated;
                updated.reserve(arr->items.size());
                for (const JsonValue& item : arr->items) {
                    if (!item.is_object()) continue;
                    RoomMember m;
                    m.player_id = item.get_string("player_id");
                    m.display_name = item.get_string("display_name");
                    const JsonValue* host_flag = item.get("host");
                    m.is_host = host_flag && host_flag->kind == JsonValue::Kind::Bool && host_flag->boolean;
                    if (!m.player_id.empty()) updated.push_back(std::move(m));
                }
                members_ = std::move(updated);
            }
            room_connected_ = true;
            status_message_ = "connected";
        } else if (type == "scene") {
            const double seq_num = msg.get_number("seq", 0);
            const uint64_t seq = seq_num > 0 ? static_cast<uint64_t>(seq_num) : 0;
            const std::string scene = msg.get_string("scene");
            if ((scene.empty() || is_safe_res_scene(scene)) && seq > room_scene_seq_) {
                room_scene_seq_ = seq;
                active_room_scene_ = scene;
                if (!scene.empty()) {
                    pulled_scene_ = scene;
                    pending_scene_change_ = scene;
                    match_expected_ = true;
                } else {
                    const bool still_in_pulled =
                        !pulled_scene_.empty() &&
                        (!get_tree() || get_tree()->get_current_scene_path() == pulled_scene_);
                    if (still_in_pulled) {
                        pending_scene_change_ = "res://scenes/room.scene";
                    }
                    pulled_scene_.clear();
                    client_pending_game_inbox_.clear();
                    match_expected_ = false;
                }
            }
        } else if (type == "reject") {
            const std::string reason = msg.get_string("reason");
            const bool return_to_servers =
                !pulled_scene_.empty() &&
                (!get_tree() || get_tree()->get_current_scene_path() == pulled_scene_);
            close_room_connections(nullptr);
            joined_ = ServerListing{};
            mode_ = Mode::Idle;
            status_message_ = reason.empty() ? "room rejected connection" : reason;
            if (can_use()) refresh_requested_ = true;
            if (return_to_servers) {
                pending_scene_change_ = "res://scenes/servers.scene";
                apply_pending_scene_change();
            }
            return;
        } else if (type == "closed") {
            const bool return_to_servers =
                !pulled_scene_.empty() &&
                (!get_tree() || get_tree()->get_current_scene_path() == pulled_scene_);
            close_room_connections(nullptr);
            joined_ = ServerListing{};
            mode_ = Mode::Idle;
            status_message_ = "room closed";
            if (can_use()) refresh_requested_ = true;
            if (return_to_servers) {
                pending_scene_change_ = "res://scenes/servers.scene";
                apply_pending_scene_change();
            }
            return;
        }
    }

    if (client_conn_ && client_conn_->get_state() == Connection::State::Closed) {
        const bool was_reached = hello_sent_;
        const bool return_to_servers =
            !pulled_scene_.empty() &&
            (!get_tree() || get_tree()->get_current_scene_path() == pulled_scene_);
        close_room_connections(nullptr);
        joined_ = ServerListing{};
        mode_ = Mode::Idle;
        status_message_ = was_reached ? "disconnected from room" : "could not connect to room";
        if (can_use()) refresh_requested_ = true;
        if (return_to_servers) {
            pending_scene_change_ = "res://scenes/servers.scene";
        }
    }
    apply_pending_scene_change();
}

void ServerSession::rebuild_host_members_and_broadcast() {
    members_.clear();
    if (owner_) {
        members_.push_back(RoomMember{owner_->player_id, account_.get_display_name(), true});
    }
    for (const auto& peer : peers_) {
        if (peer.admitted && peer.conn && peer.conn->get_state() != Connection::State::Closed) {
            members_.push_back(RoomMember{peer.player_id, peer.display_name, false});
        }
    }
    const int new_players = static_cast<int>(members_.size());
    if (new_players != config_.players) {
        config_.players = new_players;
        dirty_ = true;
    }
    const std::string payload =
        encode_roster_json(config_.display_name, config_.max_players, members_,
                           active_room_scene_, room_scene_seq_);
    for (auto& peer : peers_) {
        if (peer.admitted && peer.conn) peer.conn->send(payload, Delivery::Reliable);
    }
}

void ServerSession::close_room_connections(const char* notify_type) {
    if (notify_type && *notify_type) {
        const std::string notice = "{\"type\":" + quote_json(notify_type) + "}";
        for (auto& peer : peers_) {
            if (peer.admitted && peer.conn && peer.conn->get_state() != Connection::State::Closed) {
                peer.conn->send(notice, Delivery::Reliable);
            }
        }
        if (client_conn_ && client_conn_->is_connected()) {
            client_conn_->send(notice, Delivery::Reliable);
        }
    }
    for (auto& peer : peers_) {
        if (peer.game_channel) {
            peer.game_channel->transport = nullptr;
            peer.game_channel->transport_closed = true;
            peer.game_channel.reset();
        }
        peer.pending_game_inbox.clear();
        if (peer.conn) peer.conn->close();
    }
    peers_.clear();
    if (listener_) {
        listener_->close();
        listener_.reset();
    }
    if (client_game_channel_) {
        client_game_channel_->transport = nullptr;
        client_game_channel_->transport_closed = true;
        client_game_channel_.reset();
    }
    client_pending_game_inbox_.clear();
    match_expected_ = false;
    if (client_conn_) {
        client_conn_->close();
        client_conn_.reset();
    }
    hello_sent_ = false;
    room_connected_ = false;
    room_name_.clear();
    room_max_players_ = 0;
    members_.clear();
    active_room_scene_.clear();
    room_scene_seq_ = 0;
    last_observed_scene_.clear();
    pulled_scene_.clear();
    pending_scene_change_.clear();
    pending_join_match_peers_.clear();
}

std::string ServerSession::get_player_name() const {
    return guest_ ? guest_name_ : account_.get_display_name();
}

void ServerSession::sync_account() {
    if (in_flight_) {
        if (auto reply = account_.take_server_op_reply()) handle_reply(*reply);
        else return;
    }
    auto active = account_.get_identity();
    if (active) guest_.reset();
    else active = guest_;
    if (active == owner_) return;
    owner_ = std::move(active);
    clear_session_state();
}

void ServerSession::clear_session_state() {
    close_room_connections(nullptr);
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
                    close_room_connections("closed");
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

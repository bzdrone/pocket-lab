#pragma once

#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "engine/net/connection.h"
#include "engine/node.h"
#include "engine/online/game_services.h"
#include "engine/online/local_ip.h"
#include "engine/online/online_account.h"

namespace pocket {

namespace detail {
struct GameChannelState;
}  // namespace detail

struct RoomMember {
    std::string player_id;
    std::string display_name;
    bool is_host = false;
};

// Coordinates server hosting (registration, heartbeats, NAT WAN port
// forwarding, clean shutdown), browsing, joining, and live room membership
// on top of OnlineAccount without exposing tokens to game or scene code.
class ServerSession : public Node {
public:
    enum class Mode { Idle, Hosting, Joined };

    ServerSession(OnlineAccount& account, LocalIpProvider* local_ip,
                  ConnectionFactory* connections = nullptr);
    // Detaches any game channel that outlives the session.
    ~ServerSession() override { close_room_connections(nullptr); }

    bool can_use() const;
    Mode get_mode() const { return mode_; }
    bool is_in_room() const { return mode_ == Mode::Hosting || mode_ == Mode::Joined; }
    bool is_room_connected() const;
    bool is_busy() const { return in_flight_; }
    bool is_registered() const { return registered_; }
    bool has_searched() const { return has_searched_; }
    const ServerRegistrationRequest& get_host_config() const { return config_; }
    const ServerRegistration& get_registration() const { return registration_; }
    const ServerSearchQuery& get_filter() const { return filter_; }
    const std::vector<ServerListing>& get_listings() const { return listings_; }
    const ServerListing& get_joined() const { return joined_; }
    const std::vector<RoomMember>& get_members() const { return members_; }
    int get_room_max_players() const;
    std::string get_room_name() const;
    const std::string& get_active_room_scene() const { return active_room_scene_; }
    const std::string& get_status_message() const { return status_message_; }

    void set_host_scene(std::string_view scene_path);
    // While held, scene changes the room asks for wait, so a game can show
    // its result first. Releasing applies a waiting change and says so.
    void hold_scene_changes(bool hold) { scene_hold_ = hold; }
    bool has_held_scene_change() const { return scene_hold_ && !pending_scene_change_.empty(); }
    bool release_scene_changes();
    std::string take_pending_scene_change();
    bool request_join_match();
    std::vector<std::string> take_join_match_requests();

    // The host's end of a member's game channel; nullptr for a member who
    // has left the match or hasn't joined it yet.
    std::unique_ptr<Connection> open_peer_game_connection(const std::string& player_id);
    // A member's end. Asks to join unless the host already expects this
    // member; closing it tells the host they have left the match.
    std::unique_ptr<Connection> open_host_game_connection();
    void pump_connections();

    void set_default_service(std::string service);
    void set_default_port(int port);
    void set_default_wan_port(int port);
    int get_default_port() const { return default_port_; }
    int get_preferred_wan_port() const { return preferred_wan_port_; }

    void refresh_servers();
    void cycle_filter_region(int step = 1);
    void toggle_filter_has_space();
    void set_search_query(std::string q);

    // Names the next hosted room after `name` instead of the player.
    void set_host_room_name(std::string name) { host_room_name_ = std::move(name); }
    void start_hosting(int max_players = 4);
    void toggle_hosted_wan_port();
    void cycle_hosted_region(int step = 1);
    void adjust_hosted_players(int delta);
    void stop_hosting();

    bool join_server(size_t index);
    // Joins the room at an address without an account, for a player who was
    // given its link. A guest can't host or browse, and signing in ends it.
    // `player_id` must differ from everyone else's in the room.
    bool join_as_guest(std::string player_id, std::string display_name, std::string address, uint16_t port);
    bool is_guest() const { return guest_.has_value(); }
    void leave_server();

    // Advances timers, drains replies, and starts background operations.
    void pump(double elapsed);
    // Synchronous best-effort cleanup on clean process exit.
    void shutdown();

protected:
    void _process(double delta) override { pump(delta); }

private:
    enum class WanOp { None, Enable, Disable };

    struct RoomPeer {
        std::unique_ptr<Connection> conn;
        bool admitted = false;
        double unadmitted_seconds = 0;
        bool out_of_match = false;  // in the room, but not in its running match
        std::string player_id;
        std::string display_name;
        std::shared_ptr<detail::GameChannelState> game_channel;
        std::deque<std::string> pending_game_inbox;
    };

    bool connect_to(ServerListing room);
    std::string get_player_name() const;
    void sync_account();
    void pump_room(double elapsed);
    void pump_host_room(double elapsed);
    void pump_client_room();
    void apply_pending_scene_change();
    void broadcast_room_scene();
    void rebuild_host_members_and_broadcast();
    void close_room_connections(const char* notify_type);
    void clear_session_state();
    void handle_reply(ServerOpReply& reply);

    OnlineAccount& account_;
    LocalIpProvider* local_ip_;
    ConnectionFactory* connections_;
    std::optional<OnlineIdentity> owner_;  // who is playing: the account's player, or the guest
    std::optional<OnlineIdentity> guest_;
    std::string guest_name_;

    std::string default_service_ = "pocketlab.1";
    int default_port_ = 6869;
    int preferred_wan_port_ = 0;

    Mode mode_ = Mode::Idle;
    bool in_flight_ = false;
    std::string status_message_;

    // Hosting state.
    ServerRegistrationRequest config_;
    bool registered_ = false;
    ServerRegistration registration_;
    double heartbeat_left_ = 0;
    double dirty_cooldown_ = 0;
    bool dirty_ = false;
    double retry_left_ = 0;
    double retry_delay_ = 10.0;
    WanOp pending_wan_op_ = WanOp::None;
    bool pending_delete_ = false;
    std::string pending_delete_id_;

    // Browse state.
    ServerSearchQuery filter_{"pocketlab.1", "", false, ""};
    std::vector<ServerListing> listings_;
    bool has_searched_ = false;
    bool refresh_requested_ = false;

    // Joined state.
    ServerListing joined_;

    // Live room connection and roster state.
    std::unique_ptr<ConnectionListener> listener_;
    std::vector<RoomPeer> peers_;
    std::unique_ptr<Connection> client_conn_;
    bool hello_sent_ = false;
    bool room_connected_ = false;
    std::string room_name_;
    int room_max_players_ = 0;
    std::vector<RoomMember> members_;
    std::string active_room_scene_;
    uint64_t room_scene_seq_ = 0;
    std::string last_observed_scene_;
    std::string pulled_scene_;
    std::string pending_scene_change_;
    bool scene_hold_ = false;
    std::string host_room_name_;
    std::vector<std::string> pending_join_match_peers_;
    bool match_expected_ = false;  // the host expects this member in the match
    std::shared_ptr<detail::GameChannelState> client_game_channel_;
    std::deque<std::string> client_pending_game_inbox_;
};

}  // namespace pocket

#pragma once

#include <optional>
#include <string>
#include <vector>

#include "engine/node.h"
#include "engine/online/game_services.h"
#include "engine/online/local_ip.h"
#include "engine/online/online_account.h"

namespace pocket {

// Coordinates server hosting (registration, heartbeats, NAT WAN port
// forwarding, clean shutdown), browsing, and joining on top of OnlineAccount
// without exposing tokens to game or scene code.
class ServerSession : public Node {
public:
    enum class Mode { Idle, Hosting, Joined };

    ServerSession(OnlineAccount& account, LocalIpProvider* local_ip);

    bool can_use() const;
    Mode get_mode() const { return mode_; }
    bool is_busy() const { return in_flight_; }
    bool is_registered() const { return registered_; }
    bool has_searched() const { return has_searched_; }
    const ServerRegistrationRequest& get_host_config() const { return config_; }
    const ServerRegistration& get_registration() const { return registration_; }
    const ServerSearchQuery& get_filter() const { return filter_; }
    const std::vector<ServerListing>& get_listings() const { return listings_; }
    const ServerListing& get_joined() const { return joined_; }
    const std::string& get_status_message() const { return status_message_; }

    void set_default_service(std::string service);
    void set_default_port(int port);
    void set_default_wan_port(int port);
    int get_default_port() const { return default_port_; }
    int get_preferred_wan_port() const { return preferred_wan_port_; }

    void refresh_servers();
    void cycle_filter_region(int step = 1);
    void toggle_filter_has_space();
    void set_search_query(std::string q);

    void start_hosting(int max_players = 4);
    void toggle_hosted_wan_port();
    void cycle_hosted_region(int step = 1);
    void adjust_hosted_players(int delta);
    void stop_hosting();

    bool join_server(size_t index);
    void leave_server();

    // Advances timers, drains replies, and starts background operations.
    void pump(double elapsed);
    // Synchronous best-effort cleanup on clean process exit.
    void shutdown();

protected:
    void _process(double delta) override { pump(delta); }

private:
    enum class WanOp { None, Enable, Disable };

    void sync_account();
    void clear_session_state();
    void handle_reply(ServerOpReply& reply);

    OnlineAccount& account_;
    LocalIpProvider* local_ip_;
    std::optional<OnlineIdentity> owner_;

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
};

}  // namespace pocket

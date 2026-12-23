#include "game/online_stack.h"

#include <utility>

#include "engine/online/score_reporter.h"
#include "engine/online/server_session.h"
#include "engine/scene_tree.h"
#include "game/rally_net.h"
#include "game/town_net.h"
#ifdef __EMSCRIPTEN__
#include "platform/web/websocket_connection.h"
#else
#include "platform/net/tcp_connection.h"
#endif

namespace pocket {
namespace {

std::unique_ptr<ConnectionFactory> create_connections([[maybe_unused]] const RecordingSlot& slot,
                                                      [[maybe_unused]] std::vector<std::string> web_origins) {
#ifdef __EMSCRIPTEN__
    return create_websocket_connection_factory();
#else
    return create_tcp_connection_factory(&slot, std::move(web_origins));
#endif
}

// Takes up the account's finished requests once a frame, before the nodes
// that use them.
class AccountSync : public Node {
public:
    explicit AccountSync(OnlineAccount& account) : Node("AccountSync"), account_(account) {
        process_mode = ProcessMode::Always;
    }

protected:
    void _process(double /*delta*/) override { account_.sync(); }

private:
    OnlineAccount& account_;
};

}  // namespace

bool OnlineStack::Settings::record(Recording& recording) {
    int32_t port = server_port;
    int32_t wan = wan_port;
    const bool ok = record_value(recording, port) && record_value(recording, wan) &&
                    record_string(recording, service_url_override, 4096);
    int32_t players = room.players;
    uint8_t plays = autoplay ? 1 : 0;
    const bool room_ok = record_string(recording, room.host_room, 64) &&
                         record_string(recording, room.join_room, 64) &&
                         record_string(recording, room.scene, 256) && record_value(recording, players) &&
                         record_value(recording, plays);
    server_port = port;
    wan_port = wan;
    room.players = players;
    autoplay = plays != 0;
    return ok && room_ok;
}

OnlineStack::OnlineStack(const RecordingSlot& slot, HttpTransport* transport,
                         std::unique_ptr<LocalIpProvider> system_ip, std::unique_ptr<CredentialStore> store,
                         Settings settings)
    : playback_(false), system_ip_(std::move(system_ip)), local_ip_(system_ip_.get(), &slot),
      connections_(create_connections(slot, settings.web_origins)),
      account_(std::make_unique<OnlineAccount>(transport, std::move(store), &slot)),
      settings_(std::move(settings)) {}

OnlineStack::OnlineStack(const RecordingSlot& slot)
    : playback_(true), local_ip_(nullptr, &slot), connections_(create_connections(slot, {})),
      account_(std::make_unique<OnlineAccount>(nullptr, std::string(), &slot)) {}

OnlineStack::~OnlineStack() = default;

void OnlineStack::add_nodes(SceneTree& tree, SaveData& saves, bool services) {
    Node* root = tree.get_root();
    tree.online = account_.get();
    tree.service_url_override = settings_.service_url_override;
    tree.autoplay = settings_.autoplay;
    nodes_.push_back(root->add_child<AccountSync>(*account_));
    services_ = services;
    if (!services) return;
    tree.score_reports = root->add_child<ScoreReporter>(*account_, saves);
    nodes_.push_back(tree.score_reports);
    ServerSession* servers = root->add_child<ServerSession>(*account_, &local_ip_, connections_.get());
    servers->set_default_port(settings_.server_port);
    servers->set_default_wan_port(settings_.wan_port);
    tree.server_session = servers;
    nodes_.push_back(servers);
    nodes_.push_back(root->add_child<TownNetSession>());
    nodes_.push_back(root->add_child<RallyNetSession>());
    if (!settings_.room.host_room.empty() || !settings_.room.join_room.empty()) {
        nodes_.push_back(root->add_child<RoomAutopilot>(settings_.room));
    }
}

void OnlineStack::remove_nodes(SceneTree& tree) {
    // Playback has nothing real to end.
    if (!playback_) {
        if (tree.server_session) tree.server_session->shutdown();
        account_->settle();
    }
    tree.score_reports = nullptr;
    tree.server_session = nullptr;
    if (playback_) tree.online = nullptr;
    for (auto it = nodes_.rbegin(); it != nodes_.rend(); ++it) {
        if (Node* parent = (*it)->get_parent()) parent->remove_child(*it);
    }
    nodes_.clear();
}

}  // namespace pocket

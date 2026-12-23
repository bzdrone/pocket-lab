#pragma once

#include <memory>
#include <string>
#include <vector>

#include "engine/net/connection.h"
#include "engine/online/local_ip.h"
#include "engine/online/online_account.h"
#include "engine/recording.h"
#include "game/room_autopilot.h"

namespace pocket {

class HttpTransport;
class Node;
class SceneTree;

// The installation's online services and the nodes that use them. A live
// stack asks the device, through the recording in its slot when one is in
// progress. A playback stack answers everything from the session recording
// in its slot and never reaches the network. Both add the same nodes in
// the same order, so the game cannot tell playback from the live run.
class OnlineStack {
public:
    // Command-line choices the online nodes use; recorded with each session.
    struct Settings {
        int server_port = 0;
        int wan_port = 0;
        std::string service_url_override;
        RoomAutopilot::Plan room;  // meets other windows without the menus
        bool autoplay = false;     // games play the local player themselves
        // More web pages whose players may join; not recorded, since a
        // recording holds the decisions made with them.
        std::vector<std::string> web_origins;
        bool record(Recording& recording);
    };

    // Live. `transport` may be null; `system_ip` asks the device.
    OnlineStack(const RecordingSlot& slot, HttpTransport* transport, std::unique_ptr<LocalIpProvider> system_ip,
                std::unique_ptr<CredentialStore> store, Settings settings);
    // Playback of the recording in `slot`.
    explicit OnlineStack(const RecordingSlot& slot);
    ~OnlineStack();
    OnlineStack(const OnlineStack&) = delete;
    OnlineStack& operator=(const OnlineStack&) = delete;

    OnlineAccount& account() { return *account_; }
    Settings& settings() { return settings_; }
    bool has_services() const { return services_; }

    // Sets tree.online and adds the account's per-frame sync, then with
    // `services` the score reporter, the server session and the game
    // sessions, after the nodes already there, and the room autopilot when
    // the settings plan to host or join a room.
    void add_nodes(SceneTree& tree, SaveData& saves, bool services = true);
    // Leaves any room and settles any request, then removes the nodes.
    // Playback only removes them, and clears tree.online.
    void remove_nodes(SceneTree& tree);

private:
    bool playback_;
    bool services_ = true;
    std::unique_ptr<LocalIpProvider> system_ip_;
    RecordedLocalIp local_ip_;
    std::unique_ptr<ConnectionFactory> connections_;
    std::unique_ptr<OnlineAccount> account_;
    Settings settings_;
    std::vector<Node*> nodes_;
};

}  // namespace pocket

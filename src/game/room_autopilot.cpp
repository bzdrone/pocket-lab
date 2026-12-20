#include "game/room_autopilot.h"

#include <algorithm>

#include "engine/online/server_session.h"
#include "engine/scene_tree.h"

namespace pocket {

RoomAutopilot::RoomAutopilot(Plan& plan) : Node("RoomAutopilot"), plan_(plan) {
    process_mode = ProcessMode::Always;
}

void RoomAutopilot::_process(double delta) {
    SceneTree* tree = get_tree();
    ServerSession* room = tree ? tree->server_session : nullptr;
    wait_ = std::max(0.0, wait_ - delta);
    if (done_ || !room || !room->can_use() || room->is_busy()) return;
    if (!plan_.host_room.empty()) host(delta);
    else if (!plan_.join_room.empty()) join();
}

void RoomAutopilot::host(double /*delta*/) {
    ServerSession* room = get_tree()->server_session;
    if (room->get_mode() == ServerSession::Mode::Idle && wait_ <= 0) {
        room->set_host_room_name(plan_.host_room);
        room->start_hosting(std::max(plan_.players, 2));
        wait_ = 3;
        return;
    }
    if (room->get_mode() != ServerSession::Mode::Hosting || !room->is_registered()) return;
    if (static_cast<int>(room->get_members().size()) < std::max(plan_.players, 2)) return;
    // Everyone is in: the room follows the host into the game.
    const std::string scene = "res://scenes/" + plan_.scene + ".scene";
    finish();
    get_tree()->change_scene_to_file(scene);
}

void RoomAutopilot::finish() {
    done_ = true;
    plan_.host_room.clear();
    plan_.join_room.clear();
}

void RoomAutopilot::join() {
    ServerSession* room = get_tree()->server_session;
    if (room->get_mode() == ServerSession::Mode::Joined) {
        // The host's scene change brings this window into the game.
        if (room->is_room_connected()) finish();
        return;
    }
    if (room->get_mode() != ServerSession::Mode::Idle || wait_ > 0) return;
    const auto& listings = room->get_listings();
    for (size_t i = 0; i < listings.size(); ++i) {
        if (listings[i].display_name.rfind(plan_.join_room, 0) == 0) {
            room->join_server(i);
            wait_ = 3;
            return;
        }
    }
    room->set_search_query(plan_.join_room);
    room->refresh_servers();
    wait_ = 2;
}

}  // namespace pocket

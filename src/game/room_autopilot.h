#pragma once

#include <string>

#include "engine/node.h"

namespace pocket {

// Meets other windows of a local multi-window session without the menus:
// once signed in, one window hosts a named room and opens the game scene
// when enough members are in; the others search for that room and join it,
// and the room brings them into the game. It decides only from the frame's
// time and the online state, so a recording plays it back as it ran. Once
// it has met the room it clears the plan, so a later session does not meet
// again.
class RoomAutopilot : public Node {
public:
    struct Plan {
        std::string host_room;  // host a room with this name, or
        std::string join_room;  // join the room with this name
        std::string scene = "time_to_spare";
        int players = 2;  // members the host waits for, itself included
    };

    explicit RoomAutopilot(Plan& plan);

protected:
    void _process(double delta) override;

private:
    void host(double delta);
    void join();
    void finish();

    Plan& plan_;
    double wait_ = 0;
    bool done_ = false;
};

}  // namespace pocket

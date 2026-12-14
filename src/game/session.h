#pragma once

#include <string>
#include <vector>

#include "engine/scene_tree.h"

namespace pocket {

// The live menu requests operations. Only the session manager opens files
// and starts playback. A playback tree has no live account or library.
class SessionState : public Node {
public:
    SessionState() : Node("SessionState") { add_to_group("session_state"); }
    enum class Screen { Live, Open, Library, Play, Return };
    Screen screen = Screen::Live;
    struct Entry { std::string title, detail; };
    std::vector<Entry> entries;
    int selected = 0;
    std::string message;
    bool playback = false;

    // Public presentation only. The sign-in result can change between frames.
    enum Online : uint8_t { Available = 1, Connected = 2, Working = 4, SignedIn = 8, Posting = 16 };
    uint8_t online = 0;
};

inline SessionState* session_state(SceneTree* tree) {
    const auto nodes = tree->get_nodes_in_group("session_state");
    return nodes.empty() ? nullptr : static_cast<SessionState*>(nodes.front());
}

}  // namespace pocket

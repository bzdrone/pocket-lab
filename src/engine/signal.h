#pragma once

#include <functional>
#include <utility>
#include <vector>

namespace pocket {

// A Godot-style signal: callbacks connected to a named event on a node.
//
//   Signal<int> hit;                       // declare on the emitting node
//   int id = hit.connect([](int damage) { ... });
//   hit.emit(10);
//   hit.disconnect(id);
//
// Unlike Godot, connections are not dropped automatically when the
// listening node is freed: disconnect in the listener's _exit_tree.
template <typename... Args>
class Signal {
public:
    using Callback = std::function<void(Args...)>;

    int connect(Callback callback) {
        int id = next_id_++;
        connections_.push_back({id, std::move(callback)});
        return id;
    }

    void disconnect(int id) {
        for (auto it = connections_.begin(); it != connections_.end(); ++it) {
            if (it->id == id) {
                connections_.erase(it);
                return;
            }
        }
    }

    bool is_connected(int id) const {
        for (const auto& c : connections_) {
            if (c.id == id) return true;
        }
        return false;
    }

    int connection_count() const { return static_cast<int>(connections_.size()); }

    // Callbacks may connect or disconnect while the signal is emitting;
    // changes apply from the next emit.
    void emit(Args... args) const {
        auto snapshot = connections_;
        for (const auto& c : snapshot) c.callback(args...);
    }

private:
    struct Connection {
        int id;
        Callback callback;
    };
    std::vector<Connection> connections_;
    int next_id_ = 1;
};

}  // namespace pocket

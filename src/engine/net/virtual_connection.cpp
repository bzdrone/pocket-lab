#include "engine/net/virtual_connection.h"

#include <deque>
#include <string>
#include <utility>

namespace pocket {
namespace {

struct VirtualLink {
    std::deque<std::string> a_to_b;
    std::deque<std::string> b_to_a;
    bool a_closed = false;
    bool b_closed = false;
};

class VirtualConnection final : public Connection {
public:
    VirtualConnection(std::shared_ptr<VirtualLink> link, bool side_a)
        : link_(std::move(link)), side_a_(side_a) {}

    ~VirtualConnection() override { close(); }

    State get_state() const override {
        if (!link_) return State::Closed;
        const bool self_closed = side_a_ ? link_->a_closed : link_->b_closed;
        if (self_closed) return State::Closed;
        const bool peer_closed = side_a_ ? link_->b_closed : link_->a_closed;
        const auto& incoming = side_a_ ? link_->b_to_a : link_->a_to_b;
        if (peer_closed && incoming.empty()) return State::Closed;
        return State::Connected;
    }

    bool send(std::string_view message, Delivery) override {
        if (!link_ || link_->a_closed || link_->b_closed) return false;
        auto& outgoing = side_a_ ? link_->a_to_b : link_->b_to_a;
        outgoing.emplace_back(message);
        return true;
    }

    void poll(std::vector<std::string>* incoming) override {
        if (!link_) return;
        const bool self_closed = side_a_ ? link_->a_closed : link_->b_closed;
        if (self_closed) return;
        auto& queue = side_a_ ? link_->b_to_a : link_->a_to_b;
        while (!queue.empty()) {
            if (incoming) incoming->push_back(std::move(queue.front()));
            queue.pop_front();
        }
    }

    void close() override {
        if (!link_) return;
        if (side_a_) {
            link_->a_closed = true;
            link_->b_to_a.clear();
        } else {
            link_->b_closed = true;
            link_->a_to_b.clear();
        }
    }

private:
    std::shared_ptr<VirtualLink> link_;
    bool side_a_ = true;
};

}  // namespace

ConnectionPair create_virtual_connection_pair() {
    auto link = std::make_shared<VirtualLink>();
    return {
        std::make_unique<VirtualConnection>(link, true),
        std::make_unique<VirtualConnection>(link, false),
    };
}

}  // namespace pocket

#pragma once

// An in-memory room for tests that play through ServerSession: a stub
// server browser and in-process connections between hosts and members.

#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

#include "engine/net/connection.h"
#include "engine/net/virtual_connection.h"
#include "engine/node.h"
#include "engine/online/http.h"

namespace pocket {

struct RoomHttp final : HttpTransport {
    HttpResponse send(const HttpRequest& req) override {
        if (req.url.find("/servers") == std::string::npos) {
            return {200, R"({"access_token":"tok","expires_in":900})", ""};
        }
        if (req.method == "GET") {
            return {200,
                    R"({"service":"pocketlab.1","servers":[{"server_id":"s_1","display_name":"Host Room","address":"192.168.1.10","port":6869,"reach":"lan","players":1,"max_players":4}]})",
                    ""};
        }
        if (req.method == "POST") {
            return {200,
                    R"({"server_id":"s_1","service":"pocketlab.1","reach":"lan","lan_address":"192.168.1.10","port":6869,"expires_at":"2026-12-16T18:00:00Z","refresh_after":60})",
                    ""};
        }
        if (req.method == "DELETE") return {204, "", ""};
        return {503, "", ""};
    }
};

struct RoomScreenStub final : Node {
    RoomScreenStub() : Node("Room") {}
    bool _set(std::string_view key, const Value&) override { return key == "servers_scene"; }
};

class RoomConnections final : public ConnectionFactory {
public:
    std::unique_ptr<ConnectionListener> listen(uint16_t port) override {
        auto& slot = state_->listeners[port];
        if (slot.open) return std::make_unique<Listener>(state_, port, false);
        slot.open = true;
        slot.pending.clear();
        return std::make_unique<Listener>(state_, port, true);
    }
    std::unique_ptr<Connection> connect(std::string_view, uint16_t port) override {
        auto it = state_->listeners.find(port);
        if (it == state_->listeners.end() || !it->second.open) {
            auto dead = create_virtual_connection_pair();
            dead.a->close();
            return std::move(dead.b);
        }
        ConnectionPair pair = create_virtual_connection_pair();
        it->second.pending.push_back(std::move(pair.a));
        return std::move(pair.b);
    }

private:
    struct State {
        struct Slot {
            bool open = false;
            std::deque<std::unique_ptr<Connection>> pending;
        };
        std::map<uint16_t, Slot> listeners;
    };
    class Listener final : public ConnectionListener {
    public:
        Listener(std::shared_ptr<State> s, uint16_t p, bool open)
            : state_(std::move(s)), port_(p), open_(open) {}
        ~Listener() override { close(); }
        bool is_open() const override { return open_; }
        uint16_t get_port() const override { return port_; }
        std::unique_ptr<Connection> accept() override {
            if (!open_ || !state_) return nullptr;
            auto it = state_->listeners.find(port_);
            if (it == state_->listeners.end() || it->second.pending.empty()) return nullptr;
            auto c = std::move(it->second.pending.front());
            it->second.pending.pop_front();
            return c;
        }
        void close() override {
            if (open_ && state_) state_->listeners[port_].open = false;
            open_ = false;
        }

    private:
        std::shared_ptr<State> state_;
        uint16_t port_ = 0;
        bool open_ = false;
    };
    std::shared_ptr<State> state_ = std::make_shared<State>();
};

}  // namespace pocket

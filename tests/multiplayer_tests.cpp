// Unit tests for the shared multiplayer session kit (features/multiplayer.h):
// slots, session messages, tick estimates, the ready gate and host admission.

#include <cstdio>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "engine/net/virtual_connection.h"
#include "features/multiplayer.h"

using namespace pocket;

namespace {

int g_failures = 0;

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
            ++g_failures;                                                    \
        }                                                                    \
    } while (0)

std::vector<std::string> drain(Connection& conn) {
    std::vector<std::string> out;
    conn.poll(&out);
    return out;
}

void test_session_messages() {
    ConnectionPair pair = create_virtual_connection_pair();
    CHECK(send_session_welcome(*pair.a, {2, 4, 60, 780}));
    CHECK(send_session_refusal(*pair.a));
    CHECK(pair.a->send("\x02game", Delivery::Reliable));

    const auto got = drain(*pair.b);
    CHECK(got.size() == 3);
    if (got.size() != 3) return;

    SessionWelcome w;
    CHECK(read_session_message(got[0], &w) == SessionMessage::Welcome);
    CHECK(w.slot == 2 && w.slot_count == 4 && w.tick_rate == 60 && w.server_tick == 780);
    CHECK(read_session_message(got[1], nullptr) == SessionMessage::Refused);
    CHECK(!is_session_message(got[2]));
    CHECK(read_session_message(got[2], &w) == SessionMessage::None);

    // Malformed or out-of-range welcomes are not accepted.
    CHECK(read_session_message(got[0].substr(0, 3), &w) == SessionMessage::None);
    std::string bad_slot = got[0];
    bad_slot[1] = 4;  // slot 4 of 4
    CHECK(read_session_message(bad_slot, &w) == SessionMessage::None);
    CHECK(!send_session_welcome(*pair.a, {0, 0, 60, 0}));
    CHECK(!send_session_welcome(*pair.a, {-1, 4, 60, 0}));
    CHECK(read_session_message(std::string(1, static_cast<char>(0xFE)), &w) == SessionMessage::None);
}

void test_slot_table() {
    SlotTable slots(4);
    CHECK(slots.get_slot_count() == 4);
    CHECK(slots.admit("host") == 0);
    CHECK(slots.admit("a") == 1);
    CHECK(slots.admit("b") == 2);
    CHECK(slots.admit("a") == 1);  // a duplicate join keeps its slot
    CHECK(slots.admit("c") == 3);
    CHECK(slots.admit("d") == -1);  // full: nobody is evicted
    CHECK(slots.get_member(1) == "a" && slots.get_member(3) == "c");
    CHECK(slots.get_occupied_count() == 4);
    CHECK(slots.admit("") == -1);

    slots.release_slot(1);
    CHECK(slots.find_slot("a") == -1 && slots.get_member(1).empty());
    slots.release_slot(2);
    CHECK(slots.admit("b") == 2);  // returns to its previous slot while free
    CHECK(slots.admit("d") == 1);  // a newcomer takes the lowest free slot
    CHECK(slots.admit("a") == -1);  // a's old slot is taken and the table is full
    slots.release_slot(3);
    CHECK(slots.admit("a") == 3);

    CHECK(slots.get_member(-1).empty() && slots.get_member(9).empty());
    slots.release_slot(9);  // out of range is ignored
    slots.reset(2);
    CHECK(slots.get_occupied_count() == 0 && slots.admit("x") == 0 && slots.admit("y") == 1);
}

void test_server_tick_estimate() {
    ServerTickEstimate est;
    est.reset(100);
    CHECK(est.get_last() == 100 && est.get_estimate() == 100);
    est.advance();
    est.advance();
    CHECK(est.get_estimate() == 102);
    for (int i = 0; i < 40; ++i) est.advance();
    CHECK(est.get_estimate() == 100 + ServerTickEstimate::kMaxTicksAhead);
    est.on_server_tick(130);
    CHECK(est.get_last() == 130 && est.get_estimate() == 130);
}

void test_ready_gate() {
    ReadyGate gate;
    gate.begin({0, 1, 2, 3, 1}, 600);
    CHECK(!gate.is_settled(100));
    CHECK(gate.get_waiting_slots().size() == 4);
    gate.mark_ready(0);
    gate.mark_ready(2);
    gate.mark_ready(7);  // not expected: ignored
    CHECK(gate.is_ready(0) && !gate.is_ready(1) && !gate.is_ready(7));
    CHECK(!gate.is_settled(599));
    CHECK(gate.is_settled(600));  // the deadline settles it
    const auto late = gate.get_waiting_slots();
    CHECK(late.size() == 2 && late[0] == 1 && late[1] == 3);

    gate.begin({0, 1, 2}, 600);
    gate.mark_ready(0);
    gate.mark_ready(1);
    gate.drop_slot(2);  // a disconnect stops being waited for
    CHECK(gate.is_settled(10));
    CHECK(gate.get_waiting_slots().empty());
}

// A stand-in game server that welcomes each slot and echoes each message
// back on the same channel, prefixed with the slot it arrived on.
class EchoServer final : public MatchServer {
public:
    bool add_client(int slot, std::unique_ptr<Connection> conn) override {
        if (slot < 0 || slot >= 4 || !conn) return false;
        send_session_welcome(*conn, {slot, 4, 60, tick});
        conns[slot] = std::move(conn);
        ++adds;
        return true;
    }
    bool is_client_connected(int slot) const override {
        auto it = conns.find(slot);
        return it != conns.end() && it->second && it->second->get_state() != Connection::State::Closed;
    }
    void step_tick() override {
        ++tick;
        for (auto& [slot, conn] : conns) {
            if (!conn) continue;
            for (const std::string& msg : drain(*conn)) conn->send(std::to_string(slot) + ":" + msg);
        }
    }

    std::map<int, std::unique_ptr<Connection>> conns;
    uint64_t tick = 0;
    int adds = 0;
};

int welcomed_slot(Connection& conn) {
    for (const std::string& msg : drain(conn)) {
        SessionWelcome w;
        if (read_session_message(msg, &w) == SessionMessage::Welcome) return w.slot;
    }
    return -1;
}

void test_match_host_four_channels() {
    auto owned = std::make_unique<EchoServer>();
    EchoServer* server = owned.get();
    MatchHost host(std::move(owned), 4);

    const char* members[] = {"host", "a", "b", "c"};
    std::unique_ptr<Connection> clients[4];
    for (int i = 0; i < 4; ++i) {
        ConnectionPair pair = create_virtual_connection_pair();
        CHECK(host.admit(members[i], std::move(pair.a)) == i);
        clients[i] = std::move(pair.b);
        CHECK(welcomed_slot(*clients[i]) == i);
    }

    // Four independent channels: each client hears only its own echo.
    for (int i = 0; i < 4; ++i) clients[i]->send("ping" + std::to_string(i));
    host.step_tick();
    for (int i = 0; i < 4; ++i) {
        const auto got = drain(*clients[i]);
        CHECK(got.size() == 1);
        if (!got.empty()) CHECK(got[0] == std::to_string(i) + ":ping" + std::to_string(i));
    }

    // A fifth member is refused and nobody is evicted.
    ConnectionPair fifth = create_virtual_connection_pair();
    CHECK(host.admit("d", std::move(fifth.a)) == -1);
    const auto refusal = drain(*fifth.b);
    CHECK(refusal.size() == 1 && read_session_message(refusal[0], nullptr) == SessionMessage::Refused);
    CHECK(server->adds == 4);
    for (int i = 0; i < 4; ++i) CHECK(host.slots().get_member(i) == members[i]);

    // A duplicate join keeps the member's slot and replaces only its channel.
    ConnectionPair again = create_virtual_connection_pair();
    CHECK(host.admit("b", std::move(again.a)) == 2);
    CHECK(welcomed_slot(*again.b) == 2);
    clients[2] = std::move(again.b);
    CHECK(host.slots().get_member(1) == "a" && host.slots().get_member(3) == "c");

    // A disconnect frees the slot for the next arrival.
    clients[2]->close();
    clients[2].reset();
    host.step_tick();
    CHECK(host.slots().get_member(2).empty());
    ConnectionPair newcomer = create_virtual_connection_pair();
    CHECK(host.admit("d", std::move(newcomer.a)) == 2);
    CHECK(welcomed_slot(*newcomer.b) == 2);

    // The others keep their channels through all of it.
    clients[1]->send("still");
    host.step_tick();
    const auto still = drain(*clients[1]);
    CHECK(still.size() == 1 && !still.empty() && still[0] == "1:still");
}

}  // namespace

int main() {
    test_session_messages();
    test_slot_table();
    test_server_tick_estimate();
    test_ready_gate();
    test_match_host_four_channels();
    if (g_failures) std::printf("%d failure(s)\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}

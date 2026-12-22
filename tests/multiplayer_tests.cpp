// Unit tests for the shared multiplayer session kit (features/multiplayer.h):
// slots, session messages, tick estimates, the ready gate and host admission.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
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

// A client and a server ticking together, `up` and `down` ticks apart.
struct LeadLink {
    explicit LeadLink(uint64_t start_lead) : next(start_lead) { lead.reset(next); }

    void tick(int up, int down, InputLead::Pace pace = InputLead::Pace::Moving) {
        // Everything that has arrived is read before the server's tick runs.
        for (auto it = inputs.begin(); it != inputs.end();) {
            if (it->at > server) { ++it; continue; }
            const int margin = static_cast<int>(it->tick) - static_cast<int>(server);
            if (margin < 0) ++late;
            reports.push_back({server + static_cast<uint64_t>(down), it->tick, margin});
            last_margin = margin;
            it = inputs.erase(it);
        }
        for (auto it = reports.begin(); it != reports.end();) {
            if (it->at > server) { ++it; continue; }
            lead.on_arrival(it->tick, it->margin);
            it = reports.erase(it);
        }
        const int step = lead.advance(next, pace);
        if (step == 0) ++holds;
        most = std::max(most, step);
        for (int i = 0; i < step; ++i) inputs.push_back({server + static_cast<uint64_t>(up) + 1, next++, 0});
        ++server;
    }

    struct Packet {
        uint64_t at = 0;
        uint64_t tick = 0;
        int margin = 0;
    };
    InputLead lead;
    std::vector<Packet> inputs, reports;
    uint64_t server = 0, next = 0;
    int late = 0, holds = 0, most = 0, last_margin = 0;
};

void test_input_lead() {
    // From far too early to just in time, at any distance, and then steady.
    for (const int one_way : {0, 1, 3, 9}) {
        LeadLink link(40);
        for (int i = 0; i < 900; ++i) link.tick(one_way, one_way);
        CHECK(link.last_margin == InputLead::kTarget && link.late == 0 && link.most == 1);
        const int holds = link.holds;
        for (int i = 0; i < 2000; ++i) link.tick(one_way, one_way);
        CHECK(link.last_margin == InputLead::kTarget && link.late == 0 && link.holds == holds);
    }

    // Too late: it catches up once, not again for inputs already on the way.
    LeadLink link(4);
    for (int i = 0; i < 300; ++i) link.tick(1, 1);
    for (int i = 0; i < 60; ++i) link.tick(6, 6);
    CHECK(link.late > 0 && link.last_margin == InputLead::kTarget);
    CHECK(link.most == 2);  // a tick at a time while moving
    int late = link.late;
    for (int i = 0; i < 1000; ++i) link.tick(6, 6);
    CHECK(link.late == late);
    // And comes back when the link does, without another late input.
    for (int i = 0; i < 1500; ++i) link.tick(1, 1);
    CHECK(link.last_margin == InputLead::kTarget && link.late == late);

    // One slow packet isn't a slower connection: one tick more, no surge.
    LeadLink spike(4);
    for (int i = 0; i < 300; ++i) spike.tick(1, 1);
    const int settled = spike.last_margin;
    spike.tick(12, 1);
    for (int i = 0; i < 2000; ++i) spike.tick(1, 1);
    CHECK(spike.late == 1 && spike.last_margin == settled + 1);
    CHECK(spike.lead.get_changes().caught_up == 1 && spike.lead.get_changes().reversals <= 1);

    // Uneven arrival: the lead settles where the slowest inputs are in time.
    LeadLink uneven(12);
    unsigned random = 7;
    const auto jitter = [&random] {
        random = random * 1103515245u + 12345u;
        return static_cast<int>(random >> 16) % 4;
    };
    for (int i = 0; i < 2000; ++i) uneven.tick(2 + jitter(), 2 + jitter());
    late = uneven.late;
    int smallest = 1000, largest = 0;
    for (int i = 0; i < 4000; ++i) {
        uneven.tick(2 + jitter(), 2 + jitter());
        smallest = std::min(smallest, uneven.last_margin);
        largest = std::max(largest, uneven.last_margin);
    }
    CHECK(uneven.late == late && smallest >= 0 && largest <= 6);

    // Parked cars take the change at once. A countdown isn't held up, but
    // late inputs still catch up.
    LeadLink parked(30);
    for (int i = 0; i < 120; ++i) parked.tick(1, 1, InputLead::Pace::Still);
    CHECK(parked.last_margin == InputLead::kTarget);
    LeadLink counting(30);
    for (int i = 0; i < 500; ++i) counting.tick(1, 1, InputLead::Pace::Fixed);
    CHECK(counting.holds == 0);
    for (int i = 0; i < 100; ++i) counting.tick(40, 1, InputLead::Pace::Fixed);
    CHECK(counting.holds == 0 && counting.last_margin == InputLead::kTarget);
}

// A connection with uneven, in-order delivery, in milliseconds one way.
struct UnevenLink {
    const char* name;
    double delay, jitter;       // the shortest trip, and the mean on top
    double spike_chance, spike; // now and then a trip takes up to this much longer
    double wander;              // the shortest trip itself rises and falls by this
    double loss;
};

struct LeadReport {
    double held = 0, caught_up = 0, reversals = 0;  // per minute
    double late = 0;                                // percent of inputs
    double margin = 0;                              // mean ticks early
};

// Runs a real InputLead over it for `minutes`, after 20 seconds to settle.
LeadReport run_lead(const UnevenLink& net, int minutes) {
    unsigned random = 7;
    const auto chance = [&random] {
        random = random * 1664525u + 1013904223u;
        return (static_cast<double>(random >> 8) + 0.5) / (1u << 24);
    };
    const auto trip = [&](uint64_t now) {
        double ms = net.delay - net.jitter * std::log(chance());
        ms += net.wander * (1 + std::sin(static_cast<double>(now) / 1200));
        if (chance() < net.spike_chance) ms += chance() * net.spike;
        return ms * 60 / 1000;
    };
    struct Packet {
        double at = 0;
        uint64_t tick = 0;
        int margin = 0;
    };
    std::deque<Packet> inputs, reports;
    double last_input = 0, last_report = 0;
    InputLead lead;
    uint64_t next = 12;
    lead.reset(next);
    constexpr uint64_t kSettle = 1200;
    const uint64_t end = kSettle + static_cast<uint64_t>(minutes) * 3600;
    InputLead::Changes before;
    LeadReport report;
    double arrived = 0, late = 0;
    for (uint64_t server = 0; server < end; ++server) {
        if (server == kSettle) before = lead.get_changes();
        Packet worst;
        for (; !inputs.empty() && inputs.front().at <= static_cast<double>(server); inputs.pop_front()) {
            const uint64_t tick = inputs.front().tick;
            const int margin = static_cast<int>(tick) - static_cast<int>(server);
            if (worst.tick == 0 || margin < worst.margin) worst = {0, tick, margin};
            if (server < kSettle) continue;
            ++arrived;
            late += margin < 0;
            report.margin += margin;
        }
        if (worst.tick != 0 && chance() >= net.loss) {
            last_report = std::max(last_report, static_cast<double>(server) + trip(server));
            reports.push_back({last_report, worst.tick, worst.margin});
        }
        for (; !reports.empty() && reports.front().at <= static_cast<double>(server); reports.pop_front()) {
            lead.on_arrival(reports.front().tick, reports.front().margin);
        }
        for (int steps = lead.advance(next, InputLead::Pace::Moving); steps > 0; --steps, ++next) {
            if (chance() < net.loss) continue;
            last_input = std::max(last_input, static_cast<double>(server) + trip(server));
            inputs.push_back({last_input, next, 0});
        }
    }
    const InputLead::Changes& after = lead.get_changes();
    report.held = static_cast<double>(after.held - before.held) / minutes;
    report.caught_up = static_cast<double>(after.caught_up - before.caught_up) / minutes;
    report.reversals = static_cast<double>(after.reversals - before.reversals) / minutes;
    report.late = 100 * late / arrived;
    report.margin /= arrived;
    return report;
}

constexpr UnevenLink kConnections[] = {
    {"wired", 15, 1, 0, 0, 0, 0},
    {"home Wi-Fi", 20, 4, 0.002, 40, 0, 0.002},
    {"busy Wi-Fi", 30, 8, 0.01, 80, 0, 0.01},
    {"mobile", 50, 15, 0.01, 150, 0, 0.02},
    {"wandering delay", 20, 4, 0.002, 40, 25, 0.002},
};

// The clock settles instead of slowing down and speeding up in turns.
void test_input_lead_does_not_hunt() {
    for (const UnevenLink& net : kConnections) {
        const LeadReport report = run_lead(net, 20);
        CHECK(report.late < 0.5);
        CHECK(report.reversals < 3);
    }
    CHECK(run_lead(kConnections[0], 20).held < 0.2);
}

// Prints how often the clock changes speed on made-up connections. Not a
// test: run it by hand with multiplayer_tests --lead-report.
void print_lead_report() {
    for (const UnevenLink& net : kConnections) {
        const LeadReport r = run_lead(net, 60);
        std::printf("%-16s per minute: %4.1f held, %4.1f caught up, %4.1f reversals | late %.2f%% | "
                    "%.1f ticks early on average\n",
                    net.name, r.held, r.caught_up, r.reversals, r.late, r.margin);
    }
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

int main(int argc, char** argv) {
    if (argc > 1 && std::strcmp(argv[1], "--lead-report") == 0) {
        print_lead_report();
        return 0;
    }
    test_session_messages();
    test_slot_table();
    test_server_tick_estimate();
    test_input_lead();
    test_input_lead_does_not_hunt();
    test_ready_gate();
    test_match_host_four_channels();
    if (g_failures) std::printf("%d failure(s)\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}

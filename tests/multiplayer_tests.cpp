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
#include "engine/node2d.h"
#include "engine/scene_tree.h"
#include "features/multiplayer.h"
#include "features/rollback.h"
#include "tests/late_input_rig.h"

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

constexpr late_input::UnevenLink kConnections[] = {
    {"wired", 15, 1, 0, 0, 0, 0},
    {"home Wi-Fi", 20, 4, 0.002, 40, 0, 0.002},
    {"busy Wi-Fi", 30, 8, 0.01, 80, 0, 0.01},
    {"mobile", 50, 15, 0.01, 150, 0, 0.02},
    {"wandering delay", 20, 4, 0.002, 40, 25, 0.002},
};

// The clock settles instead of slowing down and speeding up in turns.
void test_input_lead_does_not_hunt() {
    for (const late_input::UnevenLink& net : kConnections) {
        const late_input::Report report = late_input::run(net, 20 * 3600);
        CHECK(report.late < 0.5);
        CHECK(report.reversals < 3);
    }
    CHECK(late_input::run(kConnections[0], 20 * 3600).held < 0.2);
}

// Prints how often the clock changes speed on made-up connections. Not a
// test: run it by hand with multiplayer_tests --lead-report.
void print_lead_report() {
    for (const late_input::UnevenLink& net : kConnections) {
        const late_input::Report r = late_input::run(net, 60 * 3600);
        std::printf("%-16s per minute: %4.1f held, %4.1f caught up, %4.1f reversals | late %.2f%% | "
                    "%.1f ticks early on average\n",
                    net.name, r.held, r.caught_up, r.reversals, r.late, r.margin);
    }
}

// What happens to late inputs. The loss is left out: a lost input is lost to
// all of these alike.
late_input::Report run_reliable(late_input::UnevenLink net, const late_input::Setup& setup, int minutes) {
    net.loss = 0;
    return late_input::run(net, static_cast<uint64_t>(minutes) * 3600, setup);
}

constexpr InputLead::Goal kAllOnTime{};
constexpr InputLead::Goal kMostOnTime{0.98, 0};
constexpr InputLead::Goal kOnTimeOnAverage{0.5, 0};

// One slow trip at every point of the script, or a connection that stays
// slower from there on, over a steady 33 ms connection.
late_input::Report run_events(late_input::Handler handler, double spike, double slower) {
    using namespace late_input;
    const UnevenLink steady{"steady", 33, 0, 0, 0, 0, 0};
    Report sum;
    for (uint64_t at = 0; at < kCycle; ++at) {
        Setup setup;
        setup.handler = handler;
        setup.event_at = kSettle + at;
        setup.spike = spike;
        setup.slower = slower;
        const Report r = run(steady, 2 * kCycle, setup);
        sum.taps += r.taps;
        sum.taps_lost += r.taps_lost;
        sum.path_error += r.path_error / static_cast<double>(kCycle);
        sum.worst_path_error = std::max(sum.worst_path_error, r.worst_path_error);
        sum.snaps += r.snaps * 2 * kCycle / 3600 / kCycle;  // per event
        sum.worst_snap = std::max(sum.worst_snap, r.worst_snap);
        sum.late += r.late * 2 * kCycle / 100 / kCycle;     // inputs per event
    }
    return sum;
}

// Prints what late inputs do to a car and to a character. Run it by hand
// with multiplayer_tests --late-input-report.
void print_late_input_report() {
    using namespace late_input;
    std::printf("Steering goals: lead over the host, and what it costs\n");
    const std::pair<const char*, InputLead::Goal> goals[] = {
        {"all on time", kAllOnTime}, {"98% on time", kMostOnTime}, {"on average", kOnTimeOnAverage}};
    for (const UnevenLink& net : kConnections) {
        for (const auto& [name, goal] : goals) {
            Setup setup;
            setup.goal = goal;
            const Report r = run_reliable(net, setup, 60);
            std::printf("  %-16s %-12s lead %4.1f ticks | margin %4.1f | late %6.2f%%, over %d ticks %5.2f%% | "
                        "per minute %4.1f held, %4.1f caught up, %4.1f reversals\n",
                        net.name, name, r.lead, r.margin, r.late, static_cast<int>(Host::kWindow), r.beyond_window,
                        r.held, r.caught_up, r.reversals);
        }
    }

    std::printf("\nA car, steering for all on time: one event at each point of a 4-second script\n");
    const std::pair<const char*, Handler> queues[] = {{"drop and repeat", Handler::Repeat},
                                                      {"apply next", Handler::ApplyNext}};
    const auto print_events = [&](const char* what, double ticks, double spike, double slower) {
        for (const auto& [name, handler] : queues) {
            const Report r = run_events(handler, spike, slower);
            std::printf("  %-13s %2.0f ticks  %-16s late %4.1f | taps lost %3d of %d | path off %5.1f px, worst %5.1f | "
                        "%4.1f snaps, worst %5.1f px\n",
                        what, ticks, name, r.late, r.taps_lost, r.taps, r.path_error, r.worst_path_error, r.snaps,
                        r.worst_snap);
        }
    };
    for (const double spike : {2, 3, 4, 6, 9}) print_events("one slow trip", spike, spike, 0);
    for (const double slower : {2, 3, 4, 6, 9}) print_events("stays slower", slower, 0, slower);

    const auto print_mover = [&](Mover mover, const std::vector<std::pair<const char*, std::pair<InputLead::Goal, Handler>>>& rows) {
        for (const UnevenLink& net : kConnections) {
            for (const auto& [name, how] : rows) {
                Setup setup;
                setup.mover = mover;
                setup.goal = how.first;
                setup.handler = how.second;
                const Report r = run_reliable(net, setup, 60);
                std::printf("  %-16s %-26s lead %4.1f | taps lost %4d of %d | path off %5.2f px, worst %5.1f | "
                            "%5.1f snaps a minute, worst %5.1f px | uneven for others %5.2f%% | replayed %.2f a tick\n",
                            net.name, name, r.lead, r.taps_lost, r.taps, r.path_error, r.worst_path_error, r.snaps,
                            r.worst_snap, r.uneven, r.replayed);
            }
        }
    };
    std::printf("\nA car over the same connections\n");
    print_mover(Mover::Car, {{"all on time, drop", {kAllOnTime, Handler::Repeat}},
                             {"all on time, apply next", {kAllOnTime, Handler::ApplyNext}},
                             {"98%, drop", {kMostOnTime, Handler::Repeat}},
                             {"98%, apply next", {kMostOnTime, Handler::ApplyNext}},
                             {"average, drop", {kOnTimeOnAverage, Handler::Repeat}}});
    std::printf("\nA character over the same connections\n");
    print_mover(Mover::Character, {{"all on time, drop", {kAllOnTime, Handler::Repeat}},
                                   {"average, drop", {kOnTimeOnAverage, Handler::Repeat}},
                                   {"average, move on inputs", {kOnTimeOnAverage, Handler::OnInput}},
                                   {"average, rewind", {kOnTimeOnAverage, Handler::Rewind}}});

    std::printf("\nRewinding a character next to things that move\n");
    const auto print_crossing = [](const char* what, const Corridor& start, int late_ticks) {
        const Corridor truth = cross(start, late_ticks, Replay::OnTime), alone = cross(start, late_ticks, Replay::Character);
        std::printf("  %-28s %d ticks late | on time: at %.0f | rewound alone: at %.0f%s | crate %.0f, should be %.0f | "
                    "everything rewound: %s\n",
                    what, late_ticks, truth.character, alone.character, alone.overlaps() ? ", overlapping" : "",
                    alone.crate, truth.crate, cross(start, late_ticks, Replay::Everything) == truth ? "exact" : "differs");
    };
    Corridor empty, crossing, crate;
    crossing.cart_y = -36;
    crate.crate = 35;
    print_crossing("nothing there", empty, 6);
    print_crossing("a cart in the way now", crossing, 6);
    print_crossing("a cart that was in the way", crossing, 8);
    print_crossing("a crate to push", crate, 6);
}

// The host may use a late input on the next tick instead of dropping it.
void test_input_queue_applies_late_inputs_next() {
    const auto make = [](int value) {
        StateBuffer input;
        input.put(value);
        return input;
    };
    const auto take = [](InputQueue& queue, uint64_t tick) {
        int value = -1;
        if (StateBuffer* input = queue.take(tick)) input->get(value);
        return value;
    };
    // A tap in tick 12 arrives with everything up to 13, in time for 13.
    for (const InputQueue::Late late : {InputQueue::Late::Drop, InputQueue::Late::ApplyNext}) {
        const bool next = late == InputQueue::Late::ApplyNext;
        InputQueue queue(late);
        CHECK(queue.add(10, make(0), 10) && take(queue, 10) == 0);
        CHECK(take(queue, 11) == 0 && take(queue, 12) == 0);
        CHECK(queue.add(11, make(0), 13) == next);
        CHECK(queue.add(12, make(1), 13) == next);
        CHECK(queue.add(13, make(0), 13));
        CHECK(take(queue, 13) == (next ? 1 : 0));
        CHECK(queue.get_input_tick() == (next ? 12u : 13u));
        CHECK(queue.add(14, make(0), 14) && take(queue, 14) == 0);
        CHECK(queue.add(15, make(0), 15) && take(queue, 15) == 0);
        CHECK(queue.get_input_tick() == 15);  // back on time
        // Either way the client hears that they were late.
        SnapshotTiming timing;
        queue.report_arrival(timing);
        CHECK(timing.arrival_margin == -2 && timing.late_ticks == 1);
    }

    // Every input a tick late: used a tick late, not lost.
    InputQueue queue(InputQueue::Late::ApplyNext);
    for (uint64_t now = 11; now < 20; ++now) {
        CHECK(queue.add(now - 1, make(static_cast<int>(now)), now));
        CHECK(take(queue, now) == static_cast<int>(now) && queue.get_input_tick() == now - 1);
    }
    CHECK(queue.add(18, make(99), 20) && take(queue, 20) == 19);  // a duplicate changes nothing
    // Only so late. clear() keeps the choice.
    queue.clear();
    CHECK(!queue.add(30, make(5), 31 + InputQueue::kMaxShift));
    CHECK(queue.add(31, make(6), 31 + InputQueue::kMaxShift));
    CHECK(take(queue, 31 + InputQueue::kMaxShift) == 6);
}

// Letting inputs be late brings the client closer to the host, without
// hunting, and the late ones stay within reach.
void test_steering_goals() {
    for (const late_input::UnevenLink& net : kConnections) {
        late_input::Setup setup;
        const late_input::Report all = run_reliable(net, setup, 20);
        setup.goal = kMostOnTime;
        const late_input::Report most = run_reliable(net, setup, 20);
        setup.goal = kOnTimeOnAverage;
        const late_input::Report average = run_reliable(net, setup, 20);
        CHECK(all.lead > most.lead + 0.5 && most.lead > average.lead + 0.5);
        CHECK(most.late < 2 && average.late > 2 * most.late);
        CHECK(std::abs(average.margin) < 1);
        CHECK(average.beyond_window < 0.2);
        CHECK(most.reversals < 3 && average.reversals < 3);
    }
    // It keeps up with a connection that slows down, too.
    late_input::Setup slower;
    slower.goal = kOnTimeOnAverage;
    slower.event_at = late_input::kSettle;
    slower.slower = 9;
    const late_input::Report report = late_input::run(kConnections[0], 3600, slower);
    CHECK(report.lead > 9 && std::abs(report.margin) < 1);
}

// A car can't be replayed alone. Using late inputs on the next tick saves
// the taps, and helps most when the connection has become slower.
void test_late_inputs_for_a_car() {
    using late_input::Handler;
    const late_input::Report drop = run_events(Handler::Repeat, 4, 0), next = run_events(Handler::ApplyNext, 4, 0);
    CHECK(drop.taps_lost > 0 && next.taps_lost == 0);
    CHECK(next.path_error < drop.path_error && next.snaps <= drop.snaps);
    const late_input::Report slow_drop = run_events(Handler::Repeat, 0, 4);
    const late_input::Report slow_next = run_events(Handler::ApplyNext, 0, 4);
    CHECK(slow_drop.taps_lost > 0 && slow_next.taps_lost == 0);
    CHECK(slow_next.path_error < slow_drop.path_error / 2);
}

// A lone character can use late inputs: it follows its controls although
// many are late. Dropping them at the same lead does not work.
void test_late_inputs_for_a_character() {
    using late_input::Handler;
    for (const late_input::UnevenLink& net : kConnections) {
        late_input::Setup setup;
        setup.mover = late_input::Mover::Character;
        setup.goal = kOnTimeOnAverage;
        const late_input::Report drop = run_reliable(net, setup, 20);
        CHECK(drop.taps_lost > 10 && drop.snaps > 2 && drop.path_error > 0.5);
        setup.handler = Handler::OnInput;
        const late_input::Report moved = run_reliable(net, setup, 20);
        CHECK(moved.taps_lost == 0 && moved.snaps == 0 && moved.path_error == 0);
        setup.handler = Handler::Rewind;
        const late_input::Report rewound = run_reliable(net, setup, 20);
        CHECK(rewound.taps_lost <= 1 && rewound.snaps < 0.2 && rewound.path_error < 0.1);
        // Others see it: less often when it's rewound.
        CHECK(rewound.uneven > 0 && moved.uneven > rewound.uneven);
        CHECK(rewound.replayed < 1);
    }
}

// Rewinding one character is exact among things that never move. Next to
// something that moves it isn't: the character goes through a cart that was
// there, ends up inside one that is, or doesn't push what it should have.
void test_rewinding_one_character_near_moving_things() {
    using late_input::Corridor;
    using late_input::Replay;
    const auto check = [](const Corridor& start, int late, bool same, bool overlaps) {
        const Corridor truth = cross(start, late, Replay::OnTime);
        const Corridor alone = cross(start, late, Replay::Character);
        CHECK((alone == truth) == same);
        CHECK(!truth.overlaps() && alone.overlaps() == overlaps);
        CHECK(cross(start, late, Replay::Everything) == truth);
    };
    Corridor empty, crossing, crate;
    crossing.cart_y = -36;
    crate.crate = 35;
    for (int late = 1; late <= 8; ++late) check(empty, late, true, false);
    check(crossing, 6, false, true);   // inside the cart
    check(crossing, 8, false, false);  // through where it was
    check(crate, 6, false, true);      // not pushed
}

// The smallest game on the kit's rollback: runners on a line, each with a
// speed for control, who can't pass through one another.
class Runner : public Node2D, public RollbackBody {
public:
    Runner() : Node2D("Runner") { add_to_group("runners"); }
    Node& get_rollback_node() override { return *this; }
    VisualPose get_pose() const override { return {position, 0, 0}; }
    void save_state(StateBuffer& out) const override {
        out.put(position.x);
        out.put(speed);
    }
    void load_state(StateBuffer& in) override {
        in.get(position.x);
        in.get(speed);
    }

    int speed = 0;
    std::vector<uint64_t>* feedback = nullptr;  // ticks that played feedback

protected:
    void _physics_process(double) override {
        real_t to = position.x + static_cast<real_t>(speed);
        for (Node* node : get_tree()->get_nodes_in_group("runners")) {
            const auto* other = static_cast<Runner*>(node);
            if (other == this) continue;
            if (position.x < other->position.x) to = std::min(to, other->position.x - 10);
            else to = std::max(to, other->position.x + 10);
        }
        position.x = to;
        if (feedback && get_tree()->allows(Feedback::Responsive)) feedback->push_back(get_tree()->get_physics_tick());
    }
};

// A tree with one runner per player, ten steps apart or more.
struct Track {
    Track() {
        for (int slot = 0; slot < 2; ++slot) {
            runners[slot] = tree.get_root()->add_child<Runner>();
            runners[slot]->position.x = static_cast<real_t>(slot * 100);
        }
    }
    SceneTree tree;
    Runner* runners[2] = {};
};

struct RunnerClient : RollbackGame {
    explicit RunnerClient(int local) : slot(local) { rollback.reset(0, 12); }

    bool has_partial_snapshots() const override { return partial; }
    void restore_snapshot(SceneTree&, uint64_t tick) override {
        while (!snapshots.empty() && snapshots.front().tick < tick) snapshots.pop_front();
        CHECK(!snapshots.empty() && snapshots.front().tick == tick);
        if (snapshots.empty()) return;
        for (int i = 0; i < 2; ++i) {
            if (snapshots.front().has[i]) track.runners[i]->load_state(snapshots.front().state[i]);
        }
        snapshots.pop_front();
    }
    void collect_bodies(SceneTree&, std::vector<RollbackBody*>& bodies) override {
        for (Runner* runner : track.runners) bodies.push_back(runner);
    }
    void apply_local_input(SceneTree&, StateBuffer& input) override { input.get(track.runners[slot]->speed); }
    void send_input(uint64_t tick, const StateBuffer& input) override { sent.push_back({tick, input}); }

    Track track;
    RollbackClient rollback{*this};
    int slot = 0;
    bool partial = false;
    struct Snapshot {
        uint64_t tick = 0;
        bool has[2] = {};
        StateBuffer state[2];
    };
    std::deque<Snapshot> snapshots;
    std::deque<std::pair<uint64_t, StateBuffer>> sent;
};

// A host and two clients, with the same delay each way.
struct RunnerMatch {
    // Partial: a snapshot every third tick, with one of the runners in it.
    explicit RunnerMatch(uint64_t delay_ticks, bool partial_snapshots = false)
        : delay(delay_ticks), partial(partial_snapshots) {
        for (RunnerClient& client : clients) {
            client.track.runners[client.slot]->feedback = &feedback[client.slot];
            client.partial = partial;
        }
    }

    struct Mail {
        uint64_t at = 0;
        int slot = 0;
        uint64_t tick = 0;
        StateBuffer bytes;
    };

    void tick(int speed0, int speed1) {
        const uint64_t now = host.tree.get_physics_tick();
        for (; !to_host.empty() && to_host.front().at <= now; to_host.pop_front()) {
            Mail& mail = to_host.front();
            if (!inputs[mail.slot].add(mail.tick, mail.bytes, now)) ++late;
        }
        for (int slot = 0; slot < 2; ++slot) {
            if (StateBuffer* input = inputs[slot].take(now)) input->get(host.runners[slot]->speed);
        }
        host.tree.step_physics();
        truth[now] = {host.runners[0]->position.x, host.runners[1]->position.x};
        const bool sends = !silent && (!partial || now % 3 == 0);
        for (int slot = 0; slot < 2 && sends; ++slot) {
            Mail mail{now + delay, slot, now, {}};
            SnapshotTiming timing;
            timing.tick = now;
            inputs[slot].report_arrival(timing);
            timing.write(mail.bytes);
            for (uint64_t i = 0; i < 2; ++i) {
                mail.bytes.put(!partial || now / 3 % 2 == i);
                host.runners[i]->save_state(mail.bytes);
            }
            to_clients.push_back(std::move(mail));
        }
        for (; !to_clients.empty() && to_clients.front().at <= now; to_clients.pop_front()) {
            Mail& mail = to_clients.front();
            RunnerClient& client = clients[mail.slot];
            SnapshotTiming timing;
            if (!timing.read(mail.bytes) || !client.rollback.on_snapshot(timing)) continue;
            RunnerClient::Snapshot& snapshot = client.snapshots.emplace_back();
            snapshot.tick = timing.tick;
            for (int i = 0; i < 2; ++i) {
                real_t x = 0;
                int speed = 0;
                mail.bytes.get(snapshot.has[i]);
                mail.bytes.get(x);
                mail.bytes.get(speed);
                snapshot.state[i].put(x);
                snapshot.state[i].put(speed);
            }
        }
        const int speeds[2] = {speed0, speed1};
        for (RunnerClient& client : clients) {
            StateBuffer input;
            input.put(speeds[client.slot]);
            client.rollback.advance(client.track.tree, input);
            for (auto& [tick, bytes] : client.sent) to_host.push_back({now + delay + 1, client.slot, tick, bytes});
            client.sent.clear();
            shown[client.slot][client.rollback.get_present_tick()] = {client.track.runners[0]->position.x,
                                                                      client.track.runners[1]->position.x};
        }
    }

    // Ticks from `from` on in which a client showed something else than what
    // then happened on the host.
    int count_wrong(uint64_t from) const {
        int wrong = 0;
        for (const auto& views : shown) {
            for (const auto& [tick, view] : views) {
                const auto it = truth.find(tick);
                if (tick >= from && it != truth.end() && it->second != view) ++wrong;
            }
        }
        return wrong;
    }

    uint64_t delay = 0;
    bool partial = false;
    bool silent = false;  // the host's snapshots stop arriving
    Track host;
    RunnerClient clients[2]{RunnerClient(0), RunnerClient(1)};
    InputQueue inputs[2];
    std::deque<Mail> to_host, to_clients;
    std::map<uint64_t, std::pair<real_t, real_t>> truth, shown[2];
    std::vector<uint64_t> feedback[2];
    int late = 0;
};

// The host's side: every input on its own tick, the last one across a gap.
void test_input_queue() {
    const auto make = [](int value) {
        StateBuffer input;
        input.put(value);
        return input;
    };
    const auto take = [](InputQueue& queue, uint64_t tick) {
        int value = -1;
        if (StateBuffer* input = queue.take(tick)) input->get(value);
        return value;
    };
    InputQueue queue;
    CHECK(queue.take(10) == nullptr);
    CHECK(queue.add(12, make(5), 10));
    CHECK(queue.add(12, make(6), 10));  // the first one counts
    CHECK(queue.add(15, make(7), 11));
    CHECK(take(queue, 11) == -1);
    CHECK(take(queue, 12) == 5 && take(queue, 13) == 5 && take(queue, 14) == 5);
    CHECK(take(queue, 15) == 7);
    CHECK(!queue.add(14, make(8), 16));
    CHECK(take(queue, 16) == 7);
    // The input with the least to spare is the one reported, once.
    SnapshotTiming timing;
    queue.report_arrival(timing);
    CHECK(timing.arrival_tick == 14 && timing.arrival_margin == -2 && timing.late_ticks == 1);
    queue.report_arrival(timing);
    CHECK(timing.arrival_tick == 0 && timing.late_ticks == 0);
    // Late ticks are counted, not late inputs.
    CHECK(!queue.add(15, make(9), 17) && !queue.add(16, make(9), 17) && !queue.add(16, make(9), 18));
    queue.report_arrival(timing);
    CHECK(timing.late_ticks == 2);
}

// The same with snapshots that hold one runner at a time.
void test_rollback_with_partial_snapshots() {
    for (const uint64_t delay : {0, 1, 4, 9}) {
        RunnerMatch match(delay, true);
        for (int i = 0; i < 200; ++i) match.tick(2, 1);
        CHECK(match.host.runners[1]->position.x - match.host.runners[0]->position.x == 11);
        CHECK(match.count_wrong(60) == 0);
        const uint64_t turned = match.host.tree.get_physics_tick();
        for (int i = 0; i < 200; ++i) match.tick(2, -3);
        CHECK(match.count_wrong(60) > 0);
        // Up to two more snapshots until the runner who turned is in one.
        CHECK(match.count_wrong(turned + 4 * delay + 18) == 0);
        CHECK(match.late == 0);
        for (const std::vector<uint64_t>& ticks : match.feedback) {
            for (size_t i = 1; i < ticks.size(); ++i) CHECK(ticks[i] > ticks[i - 1]);
        }
        // Nothing for five seconds, then it finds its way back.
        match.silent = true;
        for (int i = 0; i < 300; ++i) match.tick(2, 1);
        match.silent = false;
        for (int i = 0; i < 90; ++i) match.tick(2, 1);
        CHECK(match.count_wrong(match.host.tree.get_physics_tick()) == 0);
    }
}

void test_rollback() {
    for (const uint64_t delay : {0, 1, 4, 9}) {
        RunnerMatch match(delay);
        // With steady controls every screen shows exactly what the host then
        // does, contact between the runners included.
        for (int i = 0; i < 200; ++i) match.tick(2, 1);
        // Pushed up close: the second runner moves on after the first has.
        CHECK(match.host.runners[1]->position.x - match.host.runners[0]->position.x == 11);
        CHECK(match.count_wrong(60) == 0);

        // One turns round. Nobody can know before the news arrives; after
        // that every screen is exact again.
        const uint64_t turned = match.host.tree.get_physics_tick();
        for (int i = 0; i < 200; ++i) match.tick(2, -3);
        CHECK(match.count_wrong(60) > 0);
        CHECK(match.count_wrong(turned + 4 * delay + 12) == 0);
        CHECK(match.late == 0);

        // However often a tick is simulated, its feedback plays once.
        for (const std::vector<uint64_t>& ticks : match.feedback) {
            CHECK(ticks.size() > 300);
            for (size_t i = 1; i < ticks.size(); ++i) CHECK(ticks[i] > ticks[i - 1]);
        }
    }
}

void test_rollback_waits_for_a_quiet_host() {
    RunnerMatch match(1);
    for (int i = 0; i < 100; ++i) match.tick(1, 1);
    RollbackClient& rollback = match.clients[1].rollback;
    match.silent = true;
    for (int i = 0; i < 300; ++i) match.tick(1, 1);
    CHECK(rollback.get_present_tick() <= rollback.get_snapshot_tick() + RollbackClient::kMaxPredictedTicks);
    match.silent = false;
    for (int i = 0; i < 60; ++i) match.tick(1, 1);
    const uint64_t now = match.host.tree.get_physics_tick();
    CHECK(rollback.get_present_tick() >= now && rollback.get_present_tick() <= now + 14);
    CHECK(match.count_wrong(now) == 0);

    // A snapshot older than the newest changes nothing.
    SnapshotTiming old;
    old.tick = rollback.get_snapshot_tick() - 1;
    CHECK(!rollback.on_snapshot(old));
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
    if (argc > 1 && std::strcmp(argv[1], "--late-input-report") == 0) {
        print_late_input_report();
        return 0;
    }
    test_session_messages();
    test_slot_table();
    test_server_tick_estimate();
    test_input_lead();
    test_input_lead_does_not_hunt();
    test_input_queue();
    test_input_queue_applies_late_inputs_next();
    test_steering_goals();
    test_late_inputs_for_a_car();
    test_late_inputs_for_a_character();
    test_rewinding_one_character_near_moving_things();
    test_rollback();
    test_rollback_with_partial_snapshots();
    test_rollback_waits_for_a_quiet_host();
    test_ready_gate();
    test_match_host_four_channels();
    if (g_failures) std::printf("%d failure(s)\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}

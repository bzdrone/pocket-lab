#pragma once

// One player's inputs crossing an uneven connection to a host, and what
// becomes of the late ones. The input clock and InputQueue are the kit's.
// The two ways of forgiving a late input for a lone character are here,
// because no game uses them yet.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>
#include <utility>
#include <vector>

#include "features/multiplayer.h"
#include "features/rollback.h"

namespace late_input {

using namespace pocket;

// A connection with uneven, in-order delivery, in milliseconds one way.
struct UnevenLink {
    const char* name;
    double delay, jitter;       // the shortest trip, and the mean on top
    double spike_chance, spike; // now and then a trip takes up to this much longer
    double wander;              // the shortest trip itself rises and falls by this
    double loss;
};

// --- What the player controls -------------------------------------------------

enum class Mover {
    Car,        // always driving; the control steers, so a mistake adds up
    Character,  // walks left or right between two walls
};

struct Pose {
    double x = 0, y = 0, angle = 0;
    bool operator==(const Pose&) const = default;
};

inline double get_distance(const Pose& a, const Pose& b) { return std::hypot(a.x - b.x, a.y - b.y); }

constexpr double kWalkSpeed = 3;  // pixels a tick
constexpr double kWall = 80;

inline void step(Mover mover, Pose& pose, int control) {
    if (mover == Mover::Character) {
        pose.x = std::clamp(pose.x + control * kWalkSpeed, -kWall, kWall);
        return;
    }
    constexpr double kSpeed = 5.6, kTurn = 2.5 * 3.14159265358979 / 180;
    pose.angle += control * kTurn;
    pose.x += kSpeed * std::cos(pose.angle);
    pose.y += kSpeed * std::sin(pose.angle);
}

// The same four seconds again and again: taps of one and two ticks, and
// steady turns.
constexpr uint64_t kCycle = 240;
struct Press {
    uint64_t from, ticks;
    int control;
};
constexpr Press kScript[] = {{20, 1, 1}, {45, 2, -1}, {70, 1, 1}, {95, 30, 1}, {140, 30, -1}, {190, 2, 1}, {215, 2, -1}};

inline int get_control(uint64_t tick) {
    for (const Press& press : kScript) {
        if (tick % kCycle >= press.from && tick % kCycle < press.from + press.ticks) return press.control;
    }
    return 0;
}

// --- The host's side ----------------------------------------------------------

enum class Handler {
    Repeat,     // InputQueue: a late input is dropped, the repeat stands
    ApplyNext,  // InputQueue: a late input is used on the next tick
    OnInput,    // no input, no movement; late ones are caught up with
    Rewind,     // go back to the input's tick and replay this one character
};

class Host {
public:
    static constexpr int kBurst = 3;        // OnInput: the most inputs in one tick
    static constexpr uint64_t kWindow = 8;  // Rewind: how far back

    Host(Mover mover, Handler handler)
        : mover_(mover), handler_(handler),
          queue_(handler == Handler::ApplyNext ? InputQueue::Late::ApplyNext : InputQueue::Late::Drop) {}

    // `now` is the next tick to run, as in InputQueue.
    void receive(uint64_t tick, int control, uint64_t now) {
        if (handler_ == Handler::OnInput) {
            waiting_.push_back({tick, control});
        } else if (handler_ == Handler::Rewind) {
            if (tick >= now) waiting_.push_back({tick, control});
            else rewind(tick, control);
        } else {
            StateBuffer bytes;
            bytes.put(control);
            queue_.add(tick, bytes, now);
        }
    }

    void run_tick(uint64_t now) {
        const Pose before = pose;
        int steps = 1;
        if (handler_ == Handler::OnInput) {
            for (steps = 0; steps < kBurst && !waiting_.empty() && waiting_.front().tick <= now; ++steps) {
                control_ = waiting_.front().control;
                use(waiting_.front().tick);
                step(mover_, pose, control_);
                settle(waiting_.front().tick, pose);
                waiting_.pop_front();
            }
        } else if (handler_ == Handler::Rewind) {
            Past past{now, control_, false, pose};
            if (!waiting_.empty() && waiting_.front().tick == now) {
                past.control = control_ = waiting_.front().control;
                past.known = true;
                use(now);
                waiting_.pop_front();
            }
            history_.push_back(past);
            step(mover_, pose, control_);
            if (past.known) heard_ = {now, pose};
            // Out of reach of any input still to come.
            while (history_.size() > kWindow) {
                settle(history_.front().tick, history_[1].before);
                history_.pop_front();
            }
        } else {
            if (StateBuffer* input = queue_.take(now)) {
                input->get(control_);
                use(queue_.get_input_tick());
                step(mover_, pose, control_);
            }
            settle(now, pose);
        }
        // What everyone else sees: standing still, or a jump.
        if (jumped_ || (steps != 1 && (control_ != 0 || !(pose == before)))) ++uneven;
        jumped_ = false;
    }

    // The newest state that no input can change any more, or for Rewind the
    // newest that follows from inputs alone. The client compares with this.
    std::pair<uint64_t, Pose> get_confirmed() const { return heard_; }
    bool was_used(uint64_t tick) const { return tick < used_.size() && used_[tick]; }

    Pose pose;                   // what everyone else is shown
    std::vector<Pose> settled;   // by tick, once it can't change
    uint64_t replayed = 0;       // extra steps spent on rewinding
    uint64_t uneven = 0;         // ticks others see it stall or jump

private:
    struct Input {
        uint64_t tick;
        int control;
    };
    struct Past {
        uint64_t tick;
        int control;
        bool known;  // from the player, not a repeat
        Pose before;
    };

    void use(uint64_t tick) {
        if (used_.size() <= tick) used_.resize(tick + 1);
        used_[tick] = true;
    }
    void settle(uint64_t tick, const Pose& at) {
        if (settled.size() <= tick) settled.resize(tick + 1, at);
        settled[tick] = at;
        if (handler_ != Handler::Rewind) heard_ = {tick, at};
    }
    void rewind(uint64_t tick, int control) {
        const auto from = std::find_if(history_.begin(), history_.end(), [tick](const Past& p) { return p.tick == tick; });
        if (from == history_.end()) return;  // too late even for this
        use(tick);
        from->control = control;
        from->known = true;
        const Pose shown = pose;
        pose = from->before;
        for (auto it = from; it != history_.end(); ++it) {
            if (!it->known) it->control = std::prev(it)->control;
            it->before = pose;
            step(mover_, pose, it->control);
            if (it == from) heard_ = {tick, pose};
            ++replayed;
        }
        control_ = history_.back().control;
        if (get_distance(shown, pose) > 0.5) jumped_ = true;
    }

    Mover mover_;
    Handler handler_;
    InputQueue queue_;
    std::deque<Input> waiting_;
    std::deque<Past> history_;
    std::pair<uint64_t, Pose> heard_;
    std::vector<bool> used_;
    int control_ = 0;
    bool jumped_ = false;
};

// --- The player's side --------------------------------------------------------

// Moves at once by its own controls, and starts over from the host's state
// where the two differ.
class Client {
public:
    Client(Mover mover, uint64_t first_tick) : mover_(mover), first_(first_tick) {}

    void run_tick(uint64_t tick) {
        step(mover_, pose_, get_control(tick));
        past_.push_back(pose_);
    }
    // How far the picture jumped, and by what angle.
    struct Snap {
        double distance = 0, angle = 0;
        bool is_visible() const { return distance > 0.5 || angle > 0.017; }  // a degree
    };
    Snap hear(uint64_t tick, const Pose& at) {
        if (tick < first_ || tick >= first_ + past_.size()) return {};
        while (first_ < tick) {
            past_.pop_front();
            ++first_;
        }
        if (past_.front() == at) return {};
        const Pose shown = pose_;
        pose_ = past_.front() = at;
        for (size_t i = 1; i < past_.size(); ++i) {
            step(mover_, pose_, get_control(tick + i));
            past_[i] = pose_;
        }
        return {get_distance(shown, pose_), std::abs(shown.angle - pose_.angle)};
    }

private:
    Mover mover_;
    Pose pose_;
    uint64_t first_;  // the tick of past_.front()
    std::deque<Pose> past_;
};

// --- A run --------------------------------------------------------------------

struct Setup {
    InputLead::Goal goal;
    Mover mover = Mover::Car;
    Handler handler = Handler::Repeat;
    // One planned slow trip, or a connection that stays slower, in ticks.
    uint64_t event_at = 0;
    double spike = 0, slower = 0;
};

struct Report {
    double held = 0, caught_up = 0, reversals = 0;  // per minute
    double late = 0;          // percent of inputs
    double beyond_window = 0; // percent of inputs too late to rewind for
    double margin = 0;        // mean ticks early
    double lead = 0;          // mean ticks the client is ahead of the host
    int taps = 0, taps_lost = 0;
    double path_error = 0, worst_path_error = 0;  // pixels off at the end of a cycle
    double snaps = 0, worst_snap = 0;             // per minute; pixels
    double uneven = 0;        // percent of ticks others see it stall or jump
    double replayed = 0;      // extra steps a tick
};

constexpr uint64_t kSettle = 1200;

// Runs `ticks` ticks after 20 seconds to settle.
inline Report run(const UnevenLink& net, uint64_t ticks, const Setup& setup = {}) {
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
    struct Arrival {
        uint64_t tick;
        int margin;
    };
    struct Mail {  // a snapshot, sent when inputs have come in
        double at;
        std::vector<Arrival> arrivals;
        std::pair<uint64_t, Pose> state;
    };
    const bool strict = setup.goal.on_time >= 1;
    std::deque<std::pair<double, uint64_t>> inputs;
    std::deque<Mail> mail;
    double last_input = 0, last_mail = 0;
    InputLead lead(setup.goal);
    uint64_t next = 12;
    lead.reset(next);
    Host host(setup.mover, setup.handler);
    Client client(setup.mover, next);
    const uint64_t end = kSettle + ticks;
    InputLead::Changes before;
    uint64_t uneven_before = 0, replayed_before = 0;
    Report report;
    double arrived = 0, late = 0, beyond = 0, snaps = 0;
    for (uint64_t now = 0; now < end; ++now) {
        if (now == kSettle) {
            before = lead.get_changes();
            uneven_before = host.uneven;
            replayed_before = host.replayed;
        }
        std::vector<Arrival> arrivals;
        for (; !inputs.empty() && inputs.front().first <= static_cast<double>(now); inputs.pop_front()) {
            const uint64_t tick = inputs.front().second;
            const int margin = static_cast<int>(tick) - static_cast<int>(now);
            host.receive(tick, get_control(tick), now);
            // The strict clock only needs the worst of them.
            if (!strict || arrivals.empty()) arrivals.push_back({tick, margin});
            else if (margin < arrivals.front().margin) arrivals.front() = {tick, margin};
            if (now < kSettle) continue;
            ++arrived;
            late += margin < 0;
            beyond += margin < -static_cast<int>(Host::kWindow);
            report.margin += margin;
        }
        host.run_tick(now);
        if (!arrivals.empty() && chance() >= net.loss) {
            last_mail = std::max(last_mail, static_cast<double>(now) + trip(now));
            mail.push_back({last_mail, std::move(arrivals), host.get_confirmed()});
        }
        for (; !mail.empty() && mail.front().at <= static_cast<double>(now); mail.pop_front()) {
            for (const Arrival& a : mail.front().arrivals) lead.on_arrival(a.tick, a.margin);
            const Client::Snap snap = client.hear(mail.front().state.first, mail.front().state.second);
            if (now < kSettle || !snap.is_visible()) continue;
            ++snaps;
            report.worst_snap = std::max(report.worst_snap, snap.distance);
        }
        for (int steps = lead.advance(next, InputLead::Pace::Moving); steps > 0; --steps, ++next) {
            client.run_tick(next);
            if (chance() < net.loss) continue;
            double takes = trip(now);
            if (setup.event_at != 0 && now == setup.event_at) takes += setup.spike;
            if (setup.event_at != 0 && now >= setup.event_at) takes += setup.slower;
            last_input = std::max(last_input, static_cast<double>(now) + takes);
            inputs.push_back({last_input, next});
        }
        if (now >= kSettle) report.lead += static_cast<double>(next - 1) - static_cast<double>(now);
    }
    const double minutes = static_cast<double>(ticks) / 3600;
    const InputLead::Changes& after = lead.get_changes();
    report.held = (after.held - before.held) / minutes;
    report.caught_up = (after.caught_up - before.caught_up) / minutes;
    report.reversals = (after.reversals - before.reversals) / minutes;
    report.late = 100 * late / arrived;
    report.beyond_window = 100 * beyond / arrived;
    report.margin /= arrived;
    report.lead /= static_cast<double>(ticks);
    report.snaps = snaps / minutes;
    report.uneven = 100 * static_cast<double>(host.uneven - uneven_before) / static_cast<double>(ticks);
    report.replayed = static_cast<double>(host.replayed - replayed_before) / static_cast<double>(ticks);

    // Each cycle starts from where the host really was, so an old mistake
    // isn't counted again.
    int cycles = 0;
    for (uint64_t start = kSettle; start + kCycle < host.settled.size(); start += kCycle) {
        Pose ideal = host.settled[start - 1];
        for (uint64_t tick = start; tick < start + kCycle; ++tick) step(setup.mover, ideal, get_control(tick));
        const double error = get_distance(ideal, host.settled[start + kCycle - 1]);
        report.path_error += error;
        report.worst_path_error = std::max(report.worst_path_error, error);
        ++cycles;
        for (const Press& press : kScript) {
            if (press.ticks > 2) continue;
            bool used = false;
            for (uint64_t i = 0; i < press.ticks; ++i) used |= host.was_used(start + press.from + i);
            ++report.taps;
            report.taps_lost += !used;
        }
    }
    if (cycles > 0) report.path_error /= cycles;
    return report;
}

// --- Where rewinding one character stops working --------------------------------

// A character walks right along a corridor. A cart crosses it at kCartX, and
// a loose crate can be pushed along it. All are 10 pixels wide.
struct Corridor {
    static constexpr double kSize = 10, kCartX = 40, kCartSpeed = 4;
    static constexpr double kNowhere = 1000;

    double character = 20;
    double cart_y = kNowhere;  // in the corridor while within kSize of 0
    double crate = kNowhere;
    bool operator==(const Corridor&) const = default;

    // Everything moves, and meets everything else.
    void step(int control) {
        cart_y += kCartSpeed;
        double to = character + control * kWalkSpeed;
        if (std::abs(cart_y) < kSize && character <= kCartX - kSize) to = std::min(to, kCartX - kSize);
        if (character < crate) crate = std::max(crate, to + kSize);
        character = to;
    }
    // Only the character moves; nothing that can move is there.
    void step_character_alone(int control) { character += control * kWalkSpeed; }

    bool overlaps() const {
        return (std::abs(cart_y) < kSize && std::abs(character - kCartX) < kSize) ||
               std::abs(character - crate) < kSize;
    }
};

enum class Replay { OnTime, Character, Everything };

// The player walks from tick 4 on, but that input and the ones after it
// arrive `late` ticks late, all at once. The corridor just after that.
inline Corridor cross(Corridor world, int late, Replay replay) {
    constexpr int kWalkFrom = 4;
    Corridor then;
    for (int tick = 0; tick < kWalkFrom + late; ++tick) {
        if (tick == kWalkFrom) then = world;
        world.step(replay == Replay::OnTime && tick >= kWalkFrom ? 1 : 0);
    }
    if (replay == Replay::OnTime) return world;
    if (replay == Replay::Everything) world = then;
    else world.character = then.character;
    for (int i = 0; i < late; ++i) {
        if (replay == Replay::Everything) world.step(1);
        else world.step_character_alone(1);
    }
    return world;
}

}  // namespace late_input

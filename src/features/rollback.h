#pragma once

#include <cstdint>
#include <deque>
#include <vector>

#include "engine/scene_tree.h"
#include "engine/state_buffer.h"
#include "features/multiplayer.h"
#include "features/rollback_body.h"

namespace pocket {

class Node;

// Rollback for a networked match. The host runs the real simulation. Each
// client runs a little ahead of it, and on every snapshot goes back to the
// host's state and simulates everything again up to the present.
// docs/ROLLBACK.md explains the ideas and what a game has to supply.

// The timing at the front of every snapshot: the tick the state is from, and
// how early the client's controls have been arriving.
struct SnapshotTiming {
    uint64_t tick = 0;
    // The input that arrived with the least to spare since the last snapshot,
    // and by how many ticks. Tick 0: none arrived.
    uint64_t arrival_tick = 0;
    int16_t arrival_margin = 0;
    // Host ticks since the last snapshot in which an input came too late.
    uint8_t late_ticks = 0;

    void write(StateBuffer& out) const;
    bool read(StateBuffer& in);
};

// The host's side of one player's controls: one input per tick, used on the
// tick it was meant for. Without one, the last is repeated.
class InputQueue {
public:
    // What to do with an input whose tick has already run.
    enum class Late {
        Drop,       // the repeated input stands
        ApplyNext,  // use it on the next tick, up to kMaxShift ticks late
    };
    // How late an input may be used. The ones behind it wait their turn, so
    // a short tap survives; inputs the repeat already stood in for are
    // skipped to get back on time.
    static constexpr uint64_t kMaxShift = 4;

    InputQueue() = default;
    explicit InputQueue(Late late) : late_(late) {}

    void clear() { *this = InputQueue(late_); }
    // `now` is the next tick the host runs. False if the input is too late.
    bool add(uint64_t tick, const StateBuffer& input, uint64_t now);
    // The controls for tick `now`, or nullptr before the first ones.
    StateBuffer* take(uint64_t now);
    // The tick the controls in use were sent for.
    uint64_t get_input_tick() const { return last_tick_; }
    // Fills in how inputs have arrived since the last call.
    void report_arrival(SnapshotTiming& timing);

private:
    static constexpr size_t kMaxQueued = 120;
    struct Timed {
        uint64_t tick = 0;
        StateBuffer input;
    };

    void use_front();

    Late late_ = Late::Drop;
    std::deque<Timed> queue_;
    StateBuffer last_;
    uint64_t last_tick_ = 0;
    bool has_last_ = false;
    uint64_t arrival_tick_ = 0;
    int16_t arrival_margin_ = 0;
    uint64_t late_at_ = 0;  // the last host tick with a late input
    uint8_t late_ticks_ = 0;
};

// What a game supplies to RollbackClient.
class RollbackGame {
public:
    virtual ~RollbackGame() = default;

    // Snapshots may leave bodies out, to save bandwidth. The client then
    // keeps its own copy of the world at the last snapshot and steps it to
    // each new one first, so what was left out is at the same tick.
    virtual bool has_partial_snapshots() const { return false; }
    // Puts every body in the snapshot for `tick` at its state there, with the
    // controls the host last used for it. Called for the newest snapshot
    // only, or for each in turn when they are partial. This is also where
    // the game adds and removes bodies.
    virtual void restore_snapshot(SceneTree& tree, uint64_t tick) = 0;
    // Everything to simulate, in the order the host steps it.
    virtual void collect_bodies(SceneTree& tree, std::vector<RollbackBody*>& bodies) = 0;
    // Gives the local player's body its controls for the next step.
    virtual void apply_local_input(SceneTree& tree, StateBuffer& input) = 0;
    // Guesses everyone else's controls for `tick`. By default they keep the
    // ones restored with the snapshot.
    virtual void guess_controls(SceneTree& /*tree*/, uint64_t /*tick*/) {}
    virtual void send_input(uint64_t tick, const StateBuffer& input) = 0;
    // How freely the clock may change now, with `next_tick` to be run next.
    virtual InputLead::Pace get_pace(uint64_t /*next_tick*/) const { return InputLead::Pace::Moving; }
};

// The client's loop, the same on the host's own device as on every other.
class RollbackClient {
public:
    // The most ticks to simulate past the newest snapshot. A client that has
    // heard nothing for that long waits for the host.
    static constexpr uint64_t kMaxPredictedTicks = 60;

    explicit RollbackClient(RollbackGame& game) : game_(game) {}

    // Joined a match at `server_tick`; controls start `lead` ticks ahead.
    void reset(uint64_t server_tick, uint64_t lead);
    // Call before reading the rest of a snapshot. False: it is older than
    // one already read, so ignore it.
    bool on_snapshot(const SnapshotTiming& timing);
    // One client tick: sends `input`, goes back to a new snapshot if there is
    // one, and simulates up to the present.
    void advance(SceneTree& tree, const StateBuffer& input);

    // The tick everything on screen is shown at.
    uint64_t get_present_tick() const { return next_tick_ > 0 ? next_tick_ - 1 : 0; }
    uint64_t get_snapshot_tick() const { return snapshot_tick_; }
    uint64_t get_estimated_server_tick() const { return server_tick_.get_estimate(); }

    // For measurements.
    const InputLead::Changes& get_lead_changes() const { return lead_.get_changes(); }
    int get_rollbacks() const { return rollbacks_; }
    uint64_t get_simulated_ticks() const { return simulated_ticks_; }

private:
    // When the clock jumps ahead, the host repeats the last input across the
    // gap. Up to this many of the skipped ticks are sent as well.
    static constexpr uint64_t kMaxCatchUpInputs = 8;

    struct Timed {
        uint64_t tick = 0;
        StateBuffer input;
    };

    // A body in the client's copy of the world at the last snapshot.
    struct Saved {
        RollbackBody* body = nullptr;
        StateBuffer state;
    };

    void move_clock(const StateBuffer& input);
    void restore(SceneTree& tree);
    void collect(SceneTree& tree);
    void step(SceneTree& tree, uint64_t tick, TickRole role);
    void simulate(SceneTree& tree);

    RollbackGame& game_;
    ServerTickEstimate server_tick_;
    InputLead lead_;
    std::deque<Timed> history_;  // inputs since the newest snapshot, and the one before them
    std::vector<RollbackBody*> bodies_;
    std::vector<Node*> nodes_;
    std::vector<uint64_t> unread_;  // ticks of partial snapshots not restored yet
    std::vector<Saved> copy_;
    uint64_t copy_tick_ = 0;
    uint64_t next_tick_ = 0;
    uint64_t snapshot_tick_ = 0;
    uint64_t simulated_through_ = 0;
    bool has_snapshot_ = false;
    bool fresh_ = false;
    int rollbacks_ = 0;
    uint64_t simulated_ticks_ = 0;
};

}  // namespace pocket

#include "game/rally_net.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "engine/online/server_session.h"
#include "engine/scene_file.h"
#include "engine/state_buffer.h"
#include "game/common.h"

namespace pocket {
namespace {

constexpr const char* kRallyScene = "res://scenes/time_to_spare.scene";
// How fast corrections fade out. The driver's own car has to feel exact.
constexpr real_t kOwnSmoothing = 20;
constexpr real_t kRivalSmoothing = 10;
// Ticks before GO in which the countdown shows.
constexpr uint64_t kCountdown = 180;

// Rally game messages share each game channel with the kit's session
// messages, numbered below kSessionMessageBase.
enum class RallyMsg : uint8_t { Loaded = 1, Input = 2, Start = 3, Snapshot = 4, Shop = 5 };

enum DriverFlags : uint8_t { kRanked = 1, kOnStage = 2, kReady = 4, kOwnsEngine = 8 };

void put_input(StateBuffer& out, const RallyInput& input) {
    out.put(input.steer);
    out.put(input.throttle);
    out.put(input.brake);
    out.put(static_cast<uint8_t>(input.handbrake ? 1 : 0));
}

bool get_input(StateBuffer& in, RallyInput* input) {
    uint8_t handbrake = 0;
    in.get(input->steer);
    in.get(input->throttle);
    in.get(input->brake);
    in.get(handbrake);
    if (!in.ok()) return false;
    const bool finite = std::isfinite(input->steer) && std::isfinite(input->throttle) && std::isfinite(input->brake);
    input->steer = finite ? std::clamp(input->steer, -1.0f, 1.0f) : 0.0f;
    input->throttle = finite ? std::clamp(input->throttle, 0.0f, 1.0f) : 0.0f;
    input->brake = finite ? std::clamp(input->brake, 0.0f, 1.0f) : 0.0f;
    input->handbrake = handbrake != 0;
    return true;
}

}  // namespace

// --- RallyServer -------------------------------------------------------------

RallyServer::~RallyServer() = default;

bool RallyServer::start(const SceneTree& host_tree, int slot_count) {
    slot_count_ = std::clamp(slot_count, 1, RallyNetSession::kMaxDrivers);
    clients_.clear();
    gate_ = {};
    gate_started_ = false;
    grid_settled_ = false;
    stale_commands_ = 0;
    late_commands_ = 0;

    world_ = std::make_unique<SceneTree>(host_tree.get_physics_ticks_per_second());
    world_->res_root = host_tree.res_root;
    world_->registry = host_tree.registry;
    SceneError error;
    if (!world_->change_scene_now(kRallyScene, &error)) {
        std::fprintf(stderr, "rally server: %s\n", error.to_string().c_str());
        world_.reset();
        return false;
    }
    RallyStage* rally = stage();
    if (!rally) {
        world_.reset();
        return false;
    }
    rally->begin_host(slot_count_);
    return true;
}

RallyStage* RallyServer::stage() const { return world_ ? find_rally_stage(world_.get()) : nullptr; }

uint64_t RallyServer::get_tick() const { return world_ ? world_->get_physics_tick() : 0; }

uint64_t RallyServer::get_go_tick() const {
    const RallyStage* rally = stage();
    return rally ? rally->get_go_tick() : 0;
}

RallyServer::ClientSlot* RallyServer::find_client(int slot) {
    for (ClientSlot& client : clients_) {
        if (client.slot == slot) return &client;
    }
    return nullptr;
}

void RallyServer::set_member(int slot, const std::string& member_id) {
    if (slot < 0 || slot >= slot_count_) return;
    // The new channel replaces this one before a tick could notice.
    if (find_client(slot)) keep_result(slot);
    members_[static_cast<size_t>(slot)] = member_id;
}

// A returning member gets back their bank, gear and stages, never this
// stage's payout twice: after GO a reconnect drives unranked.
void RallyServer::keep_result(int slot) {
    RallyStage* rally = stage();
    const RallyDriver* driver = rally ? rally->get_driver(slot) : nullptr;
    const std::string& member = members_[static_cast<size_t>(slot)];
    if (!driver || member.empty()) return;
    std::erase_if(kept_, [&](const KeptResult& k) { return k.member_id == member; });
    KeptResult kept{member, *driver, TyreKind::Street, false};
    if (const RallyCar* car = find_rally_car(world_.get(), slot)) {
        kept.tyre = car->get_tyre();
        kept.engine = car->has_engine_upgrade();
    }
    kept_.push_back(std::move(kept));
}

bool RallyServer::add_client(int slot, std::unique_ptr<Connection> conn) {
    RallyStage* rally = stage();
    if (!rally || !conn || slot < 0 || slot >= slot_count_) return false;
    std::erase_if(clients_, [slot](const ClientSlot& c) { return c.slot == slot; });
    // A new member starts with the standard setup and an empty bank.
    RallyDriver driver;
    TyreKind tyre = TyreKind::Street;
    bool engine = false;
    const std::string& member = members_[static_cast<size_t>(slot)];
    for (auto it = kept_.begin(); it != kept_.end(); ++it) {
        if (member.empty() || it->member_id != member) continue;
        driver.bank = it->driver.bank;
        driver.completed_stages = it->driver.completed_stages;
        driver.owned_tyres = it->driver.owned_tyres;
        driver.owns_engine_upgrade = it->driver.owns_engine_upgrade;
        driver.ranked_starts = it->driver.ranked_starts;
        tyre = it->tyre;
        engine = it->engine;
        kept_.erase(it);
        break;
    }
    *rally->edit_driver(slot) = driver;
    if (RallyCar* car = rally->spawn_car(slot)) {
        car->set_tyre(tyre);
        car->set_engine_upgraded(engine);
    }
    rally->park_driver(slot);
    ClientSlot entry;
    entry.slot = slot;
    entry.occupant = next_occupant_++;
    entry.conn = std::move(conn);
    clients_.push_back(std::move(entry));
    ClientSlot& client = clients_.back();
    send_session_welcome(*client.conn, {slot, slot_count_, world_->get_physics_ticks_per_second(), get_tick()});
    send_start(client);

    // A driver admitted while the grid is still loading waits with the rest.
    if (gate_started_ && !grid_settled_) {
        std::vector<int> slots;
        for (const ClientSlot& c : clients_) slots.push_back(c.slot);
        const uint64_t deadline = gate_.get_deadline_tick();
        std::vector<int> ready;
        for (const ClientSlot& c : clients_) {
            if (c.loaded) ready.push_back(c.slot);
        }
        gate_.begin(slots, deadline);
        for (int s : ready) gate_.mark_ready(s);
    }
    return true;
}

bool RallyServer::is_client_connected(int slot) const {
    for (const ClientSlot& client : clients_) {
        if (client.slot == slot) return client.conn && client.conn->get_state() != Connection::State::Closed;
    }
    return false;
}

void RallyServer::send_start(ClientSlot& client) const {
    const RallyStage* rally = stage();
    const RallyCourse* course = find_rally_course(world_.get());
    StateBuffer msg;
    msg.put(RallyMsg::Start);
    msg.put(client.occupant);
    msg.put(static_cast<uint8_t>(course ? course->get_stage() : 1));
    msg.put(rally ? rally->get_go_tick() : uint64_t{0});
    client.conn->send(msg.as_string_view(), Delivery::Reliable);
}

void RallyServer::handle_message(ClientSlot& client, std::string_view raw) {
    if (raw.empty() || is_session_message(raw)) return;
    StateBuffer in;
    in.assign_bytes(raw);
    RallyMsg type{};
    uint32_t occupant = 0;
    in.get(type);
    in.get(occupant);
    if (!in.ok()) return;
    // Commands from a previous occupant of this slot are stale.
    if (occupant != client.occupant) {
        ++stale_commands_;
        return;
    }
    if (type == RallyMsg::Loaded) {
        if (client.loaded) return;
        client.loaded = true;
        if (!grid_settled_) gate_.mark_ready(client.slot);
        else place_late_arrival(client);
        return;
    }
    if (type == RallyMsg::Shop) {
        uint8_t item = 0;
        in.get(item);
        if (in.ok()) stage()->host_shop(client.slot, item);
        return;
    }
    if (type == RallyMsg::Input) {
        uint64_t tick = 0;
        RallyInput command;
        in.get(tick);
        if (!get_input(in, &command)) return;
        StateBuffer input;
        put_input(input, command);
        if (!client.inputs.add(tick, input, get_tick())) ++late_commands_;
    }
}

// The grid takes every starter that has loaded, two rows of two, rotating
// the front row from stage to stage. The rest join as late arrivals.
void RallyServer::settle_grid() {
    grid_settled_ = true;
    RallyStage* rally = stage();
    const RallyCourse* course = find_rally_course(world_.get());
    const int stage_number = course ? course->get_stage() : 1;
    const uint64_t go = get_tick() + kRallyGoLead;
    rally->set_go_tick(go);
    std::vector<int> starters;
    for (const ClientSlot& client : clients_) {
        if (client.loaded && gate_.is_ready(client.slot)) starters.push_back(client.slot);
    }
    std::sort(starters.begin(), starters.end());
    for (size_t i = 0; i < starters.size(); ++i) {
        rally->place_on_grid(starters[i], static_cast<int>((i + static_cast<size_t>(stage_number) - 1) % 4));
    }
    for (ClientSlot& client : clients_) send_start(client);
}

void RallyServer::place_late_arrival(ClientSlot& client) {
    RallyStage* rally = stage();
    if (rally->get_phase() != RallyStage::Phase::Racing) {
        rally->place_in_service(client.slot);  // joins the next grid
        return;
    }
    if (rally->get_go_tick() == 0 || get_tick() < rally->get_go_tick()) {
        // Still before GO: take the next free grid position.
        for (int grid = 0; grid < 4; ++grid) {
            if (!rally->is_grid_taken(grid)) {
                rally->place_on_grid(client.slot, grid);
                return;
            }
        }
    }
    rally->place_unranked(client.slot);
}

void RallyServer::step_tick() {
    RallyStage* rally = stage();
    if (!rally) return;
    const uint64_t tick = get_tick();

    std::vector<std::string> incoming;
    for (ClientSlot& client : clients_) {
        if (!client.conn) continue;
        incoming.clear();
        client.conn->poll(&incoming);
        for (const std::string& raw : incoming) handle_message(client, raw);
    }
    // A disconnect removes that driver from the race and the loading wait.
    for (const ClientSlot& client : clients_) {
        if (!client.conn || client.conn->get_state() == Connection::State::Closed) {
            keep_result(client.slot);
            rally->park_driver(client.slot);
            gate_.drop_slot(client.slot);
        }
    }
    std::erase_if(clients_, [](const ClientSlot& c) {
        return !c.conn || c.conn->get_state() == Connection::State::Closed;
    });

    if (!gate_started_ && !clients_.empty()) {
        std::vector<int> slots;
        for (const ClientSlot& client : clients_) slots.push_back(client.slot);
        gate_.begin(slots, tick + kRallyLoadDeadline);
        for (const ClientSlot& client : clients_) {
            if (client.loaded) gate_.mark_ready(client.slot);
        }
        gate_started_ = true;
    }
    if (gate_started_ && !grid_settled_ && gate_.is_settled(tick)) settle_grid();

    for (ClientSlot& client : clients_) {
        RallyInput command;
        if (StateBuffer* input = client.inputs.take(tick)) get_input(*input, &command);
        if (RallyCar* car = find_rally_car(world_.get(), client.slot)) car->set_command(command);
    }

    world_->step_physics();
    // After service every loaded driver takes the next grid, ranked.
    if (rally->take_next_stage() != 0) {
        std::vector<int> slots;
        for (const ClientSlot& client : clients_) slots.push_back(client.slot);
        gate_.begin(slots, get_tick());
        for (const ClientSlot& client : clients_) {
            if (client.loaded) gate_.mark_ready(client.slot);
        }
        settle_grid();
    }
    for (ClientSlot& client : clients_) send_snapshot(client, tick);
}

void RallyServer::send_snapshot(ClientSlot& client, uint64_t tick) {
    const RallyStage* rally = stage();
    StateBuffer msg;
    const RallyCourse* course = find_rally_course(world_.get());
    SnapshotTiming timing;
    timing.tick = tick;
    client.inputs.report_arrival(timing);
    msg.put(RallyMsg::Snapshot);
    timing.write(msg);
    msg.put(rally->get_go_tick());
    msg.put(static_cast<uint8_t>(rally->get_phase()));
    msg.put(static_cast<uint8_t>(course ? course->get_stage() : 1));
    msg.put(rally->get_service_deadline());
    uint8_t count = 0;
    for (int slot = 0; slot < rally->get_driver_count(); ++slot) {
        const RallyDriver* driver = rally->get_driver(slot);
        if (driver && driver->present && find_rally_car(world_.get(), slot)) ++count;
    }
    msg.put(count);
    for (int slot = 0; slot < rally->get_driver_count(); ++slot) {
        const RallyDriver* driver = rally->get_driver(slot);
        const RallyCar* car = find_rally_car(world_.get(), slot);
        if (!driver || !driver->present || !car) continue;
        msg.put(static_cast<uint8_t>(slot));
        msg.put(static_cast<uint8_t>((driver->ranked ? kRanked : 0) | (driver->on_stage ? kOnStage : 0) |
                                     (driver->ready ? kReady : 0) | (driver->owns_engine_upgrade ? kOwnsEngine : 0)));
        msg.put(driver->time_remaining);
        msg.put(driver->time_to_spare);
        msg.put(static_cast<uint8_t>(driver->checkpoints_crossed));
        msg.put(driver->bank);
        msg.put(static_cast<uint8_t>(driver->completed_stages));
        msg.put(static_cast<uint8_t>(driver->owned_tyres));
        msg.put(static_cast<uint8_t>(driver->ranked_starts));
        StateBuffer state;
        car->write_state(state);
        msg.put_bytes(state.as_string_view().data(), state.size());
        put_input(msg, car->get_command());
    }
    client.conn->send(msg.as_string_view(), Delivery::Unreliable);
}

// --- RallyClient -------------------------------------------------------------

RallyClient::RallyClient(std::unique_ptr<Connection> conn) : conn_(std::move(conn)) {}

RallyClient::~RallyClient() = default;

void RallyClient::handle_welcome(SceneTree& client_tree, const SessionWelcome& welcome) {
    welcomed_ = true;
    local_slot_ = welcome.slot;
    slot_count_ = welcome.slot_count;
    rollback_.reset(welcome.server_tick, kRallyStartLead);
    racers_.clear();
    loaded_sent_ = false;
    occupant_ = 0;  // the next Start names it
    if (RallyStage* rally = find_rally_stage(&client_tree)) rally->begin_client(slot_count_, local_slot_);
    // A joined device keeps the rally on screen when the room moves on, so
    // the standings can show first.
    ServerSession* session = client_tree.server_session;
    if (session && session->get_mode() == ServerSession::Mode::Joined) session->hold_scene_changes(true);
}

void RallyClient::poll_network(SceneTree& client_tree) {
    if (!conn_) return;
    std::vector<std::string> incoming;
    conn_->poll(&incoming);
    for (const std::string& raw : incoming) {
        if (is_session_message(raw)) {
            SessionWelcome welcome;
            const SessionMessage message = read_session_message(raw, &welcome);
            if (message == SessionMessage::Refused) refused_ = true;
            else if (message == SessionMessage::Welcome) handle_welcome(client_tree, welcome);
            continue;
        }
        if (!welcomed_ || raw.empty()) continue;
        StateBuffer in;
        in.assign_bytes(raw);
        RallyMsg type{};
        in.get(type);
        if (type == RallyMsg::Start) {
            uint8_t stage_number = 1;
            uint64_t go = 0;
            in.get(occupant_);
            in.get(stage_number);
            in.get(go);
            if (!in.ok()) continue;
            go_tick_ = go;
            if (RallyStage* rally = find_rally_stage(&client_tree)) rally->set_go_tick(go);
        } else if (type == RallyMsg::Snapshot) {
            handle_snapshot(client_tree, in);
        }
    }
}

void RallyClient::handle_snapshot(SceneTree& client_tree, StateBuffer& in) {
    RallyStage* rally = find_rally_stage(&client_tree);
    if (!rally) return;
    SnapshotTiming timing;
    uint64_t go = 0;
    uint8_t phase = 0;
    uint8_t stage_number = 1;
    uint64_t service_deadline = 0;
    uint8_t count = 0;
    timing.read(in);
    in.get(go);
    in.get(phase);
    in.get(stage_number);
    in.get(service_deadline);
    in.get(count);
    if (!in.ok() || phase > static_cast<uint8_t>(RallyStage::Phase::PracticeClear)) return;
    if (!rollback_.on_snapshot(timing)) return;
    rally->apply_host_phase(static_cast<RallyStage::Phase>(phase), stage_number, service_deadline);
    if (go != go_tick_) {
        go_tick_ = go;
        rally->set_go_tick(go);
    }

    racers_.clear();
    for (uint8_t i = 0; i < count; ++i) {
        uint8_t slot = 0;
        uint8_t flags = 0;
        RallyDriver state;
        uint8_t checkpoints = 0;
        uint8_t completed = 0;
        uint8_t owned_tyres = 1;
        uint8_t ranked_starts = 0;
        in.get(slot);
        in.get(flags);
        in.get(state.time_remaining);
        in.get(state.time_to_spare);
        in.get(checkpoints);
        in.get(state.bank);
        in.get(completed);
        in.get(owned_tyres);
        in.get(ranked_starts);
        if (!in.ok() || slot >= rally->get_driver_count()) return;
        RallyDriver* driver = rally->edit_driver(slot);
        driver->present = true;
        driver->ranked = (flags & kRanked) != 0;
        driver->on_stage = (flags & kOnStage) != 0;
        driver->time_remaining = state.time_remaining;
        driver->time_to_spare = state.time_to_spare;
        driver->checkpoints_crossed = checkpoints;
        driver->bank = state.bank;
        driver->ready = (flags & kReady) != 0;
        driver->owns_engine_upgrade = (flags & kOwnsEngine) != 0;
        driver->completed_stages = completed;
        driver->owned_tyres = owned_tyres;
        driver->ranked_starts = ranked_starts;

        Racer racer;
        racer.slot = slot;
        if (!in.get_bytes(racer.state) || !get_input(in, &racer.command)) return;
        RallyCar* car = rally->spawn_car(slot);
        if (!car) return;
        car->smoother.decay_rate = slot == local_slot_ ? kOwnSmoothing : kRivalSmoothing;
        racers_.push_back(std::move(racer));
    }
    // Cars the host no longer reports have left.
    for (int slot = 0; slot < rally->get_driver_count(); ++slot) {
        const bool reported = std::any_of(racers_.begin(), racers_.end(), [slot](const Racer& r) { return r.slot == slot; });
        if (slot == local_slot_ || reported) continue;
        if (RallyDriver* driver = rally->edit_driver(slot); driver->present) {
            driver->present = false;
            rally->remove_car(slot);
        }
    }
}

void RallyClient::send_input(uint64_t tick, const StateBuffer& input) {
    if (!conn_ || !conn_->is_connected() || occupant_ == 0) return;
    StateBuffer msg;
    msg.put(RallyMsg::Input);
    msg.put(occupant_);
    msg.put(tick);
    msg.append(input);
    conn_->send(msg.as_string_view(), Delivery::Unreliable);
}

// The clock may change freely while the cars are parked, but the countdown
// runs on it, so holding it would delay this driver's GO.
InputLead::Pace RallyClient::get_pace(uint64_t next_tick) const {
    if (!racing_ || go_tick_ == 0 || next_tick + kCountdown < go_tick_) return InputLead::Pace::Still;
    return next_tick <= go_tick_ ? InputLead::Pace::Fixed : InputLead::Pace::Moving;
}

void RallyClient::restore_snapshot(SceneTree& client_tree, uint64_t) {
    for (Racer& racer : racers_) {
        RallyCar* car = find_rally_car(&client_tree, racer.slot);
        if (!car) continue;
        racer.state.rewind();
        car->read_state(racer.state);
        car->set_command(racer.command);
    }
}

void RallyClient::collect_bodies(SceneTree& client_tree, std::vector<RollbackBody*>& bodies) {
    for (const Racer& racer : racers_) {
        RallyCar* car = find_rally_car(&client_tree, racer.slot);
        if (car && !car->is_queued_for_deletion()) bodies.push_back(car);
    }
}

void RallyClient::apply_local_input(SceneTree& client_tree, StateBuffer& input) {
    RallyInput command;
    RallyCar* car = find_rally_car(&client_tree, local_slot_);
    if (car && get_input(input, &command)) car->set_command(command);
}

void RallyClient::advance_tick(SceneTree& client_tree) {
    poll_network(client_tree);
    RallyStage* rally = find_rally_stage(&client_tree);
    if (!welcomed_ || !rally) {
        client_tree.finish_client_tick();
        return;
    }
    if (!loaded_sent_ && !hold_loading_ && occupant_ != 0 && conn_ && conn_->is_connected()) {
        StateBuffer msg;
        msg.put(RallyMsg::Loaded);
        msg.put(occupant_);
        conn_->send(msg.as_string_view(), Delivery::Reliable);
        loaded_sent_ = true;
    }

    // The host has gone, or the room is taking this device elsewhere: show
    // the standings so far first.
    if (!rally->has_host_left() &&
        ((conn_ && conn_->get_state() == Connection::State::Closed) ||
         (client_tree.server_session && client_tree.server_session->has_held_scene_change()))) {
        rally->show_host_left();
    }
    if (const int item = rally->take_shop_request(); item >= 0 && conn_ && conn_->is_connected() && occupant_ != 0) {
        StateBuffer msg;
        msg.put(RallyMsg::Shop);
        msg.put(occupant_);
        msg.put(static_cast<uint8_t>(item));
        conn_->send(msg.as_string_view(), Delivery::Reliable);
    }

    racing_ = rally->get_phase() == RallyStage::Phase::Racing;
    StateBuffer input;
    put_input(input, client_tree.paused ? RallyInput{} : read_rally_input(client_tree.input()));
    rollback_.advance(client_tree, input);
    rally->step_client(rollback_.get_estimated_server_tick(), get_present_tick(), client_tree.get_physics_delta());
    client_tree.finish_client_tick();
}

// --- RallyNetSession ---------------------------------------------------------

RallyNetSession::RallyNetSession() : MultiplayerSession("RallyNetSession", kRallyScene, kMaxDrivers) {
    add_to_group("rally_net_session");
}

RallyServer* RallyNetSession::server() const {
    return host() ? static_cast<RallyServer*>(&host()->server()) : nullptr;
}

RallyClient* RallyNetSession::client() const { return static_cast<RallyClient*>(match_client()); }

std::unique_ptr<MatchServer> RallyNetSession::create_server(const SceneTree& host_tree, int slot_count) {
    auto server = std::make_unique<RallyServer>();
    if (!server->start(host_tree, slot_count)) return nullptr;
    return server;
}

std::unique_ptr<MatchClient> RallyNetSession::create_client(std::unique_ptr<Connection> conn) {
    return std::make_unique<RallyClient>(std::move(conn));
}

void RallyNetSession::on_match_left(SceneTree& tree) {
    if (tree.server_session) tree.server_session->hold_scene_changes(false);
}

RallyNetSession* find_rally_net_session(SceneTree* tree) {
    if (!tree) return nullptr;
    const auto nodes = tree->get_nodes_in_group("rally_net_session");
    return nodes.empty() ? nullptr : static_cast<RallyNetSession*>(nodes.front());
}

}  // namespace pocket

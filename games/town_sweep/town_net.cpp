#include "game/town_net.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <utility>

#include "engine/scene_file.h"
#include "game/common.h"

namespace pocket {
namespace {

using Clock = std::chrono::steady_clock;
double micros(Clock::time_point start) {
    return std::chrono::duration<double, std::micro>(Clock::now() - start).count();
}

// The session welcome comes from the shared kit (features/multiplayer.h).
enum class TownMsg : uint8_t { Input = 2, Snapshot = 3, TownCleared = 4, JoinCatchup = 5 };
enum class Change : uint8_t { Create = 0, Update = 1, Destroy = 2 };
enum class Unit : uint8_t { Local = 0, Teammate = 1, Spawn = 2 };

// The player's own tank has to feel exact, so its corrections fade fastest.
constexpr real_t kOwnSmoothing = 20;
constexpr real_t kOthersSmoothing = 10;
// A teammate who turns round is off by twice the distance driven since: up
// to 100 px with 150 ms each way. That is still better glided than jumped.
constexpr real_t kOthersSnapDistance = 120;
// Ticks after joining in which the clock may still jump.
constexpr uint64_t kSettleTicks = 90;

void put_input(StateBuffer& out, const PlayerInput& input) {
    out.put(input.turn);
    out.put(input.drive);
    out.put(input.fire);
}

// The numbers may come from a changed client: only what a player's controls
// could send gets through.
bool get_input(StateBuffer& in, PlayerInput* input) {
    uint8_t fire = 0;
    in.get(input->turn);
    in.get(input->drive);
    in.get(fire);
    const bool finite = std::isfinite(input->turn) && std::isfinite(input->drive);
    input->turn = finite ? std::clamp(input->turn, -1.0f, 1.0f) : 0.0f;
    input->drive = finite ? std::clamp(input->drive, -1.0f, 1.0f) : 0.0f;
    input->fire = fire != 0;
    return in.ok();
}

void put_town_result(StateBuffer& out, const TownResult& r) {
    out.put(r.town_index);
    out.put_string(r.title);
    out.put(r.points_earned);
    out.put(r.duration_seconds);
    out.put(r.p1_kills);
    out.put(r.p2_kills);
}

bool get_town_result(StateBuffer& in, TownResult& r) {
    in.get(r.town_index);
    in.get_string(r.title);
    in.get(r.points_earned);
    in.get(r.duration_seconds);
    in.get(r.p1_kills);
    in.get(r.p2_kills);
    return in.ok();
}

Unit unit_type(const ControlledVehicle& body) {
    if (body.is_in_group("wingman")) return Unit::Teammate;
    if (body.is_in_group("players")) return Unit::Local;
    return Unit::Spawn;
}

BotVehicleController* driver(ControlledVehicle& body) {
    if (unit_type(body) != Unit::Spawn) return nullptr;
    Node* controller = body.get_parent()->get_node("Controller");
    return static_cast<BotVehicleController*>(controller);
}

MovementIntent compute_intent(ControlledVehicle& body) {
    MovementIntent order;
    if (auto* brain = driver(body)) {
        const auto& route = brain->get_active_path().waypoints;
        order.valid = !route.empty();
        if (order.valid) order.goal = route.back();
        if (const auto* other = as_controlled_vehicle(body.nearest_opponent())) {
            order.target = other->get_owner_id();
        }
    }
    return order;
}

void save_creation(StateBuffer& out, const ControlledVehicle& body) {
    const Unit type = unit_type(body);
    out.put(type);
    if (type == Unit::Spawn) out.put_string(body.unit_scene);
}

ControlledVehicle* create_replica(SceneTree& client, StateBuffer& in) {
    Unit type{};
    in.get(type);
    const auto arenas = client.get_nodes_in_group("vehicle_world");
    if (arenas.empty()) return nullptr;
    Node* arena = arenas.front();
    if (type != Unit::Spawn) {
        return as_controlled_vehicle(arena->get_node(type == Unit::Local ? "Crew/You/Tank" : "Crew/Wingman/Tank"));
    }
    std::string path;
    in.get_string(path);
    SceneError error;
    auto unit = client.instantiate(path, &error);
    if (!unit) return nullptr;
    return as_controlled_vehicle(arena->add_child(std::move(unit))->get_node("Body"));
}

// Shows which seat this device drives, once the host has admitted it.
class NetSlotStatus final : public HudStatus {
public:
    explicit NetSlotStatus(const TownNetSession& session)
        : HudStatus("NetSlotStatus"), session_(session) {}

    std::string hud_text() const override {
        const TownClient* client = session_.client();
        if (!client || !client->is_welcomed()) return "YOU: JOINING";
        std::string text = client->get_local_slot() == 0 ? "YOU: P1" : "YOU: P2";
        if (session_.is_hosting()) text += " (HOST)";
        return text;
    }
    std::string summary_text() const override {
        const TownClient* client = session_.client();
        if (!client || !client->is_welcomed()) return "joining";
        return client->get_local_slot() == 0 ? "p1" : "p2";
    }

private:
    const TownNetSession& session_;
};

}  // namespace

// --- TownServer ------------------------------------------------------------

TownServer::TownServer(ReplicationOptions options) : options_(options) {}
TownServer::~TownServer() = default;

bool TownServer::start(const SceneTree& host_tree, int player_slots) {
    player_slots_ = std::clamp(player_slots, 1, 2);
    clients_.clear();
    tick_ = 0;
    send_phase_ = 0;
    broadcasted_results_ = 0;
    late_commands_ = 0;
    stats_ = ReplicationStats{};

    world_ = std::make_unique<SceneTree>(host_tree.get_physics_ticks_per_second());
    world_->res_root = host_tree.res_root;
    world_->registry = host_tree.registry;
    world_->get_root()->add_child<TownCoopConfig>(player_slots_, false);

    SceneError error;
    if (!world_->change_scene_now("res://scenes/townsweep.scene", &error)) {
        std::fprintf(stderr, "town server: %s\n", error.to_string().c_str());
        world_.reset();
        return false;
    }
    town_ = town_index(*world_);
    connect_arena_events();
    return true;
}

bool TownServer::add_client(int slot, std::unique_ptr<Connection> conn) {
    if (!world_ || !conn || slot < 0 || slot >= player_slots_) return false;
    std::erase_if(clients_, [slot](const ClientSlot& c) { return c.slot == slot; });
    ClientSlot entry;
    entry.slot = slot;
    entry.conn = std::move(conn);
    clients_.push_back(std::move(entry));
    send_welcome(clients_.back());
    send_join_catchup(clients_.back());
    return true;
}

bool TownServer::is_client_connected(int slot) const {
    for (const auto& c : clients_) {
        if (c.slot == slot) return c.conn && c.conn->get_state() != Connection::State::Closed;
    }
    return false;
}

size_t TownServer::connected_client_count() const {
    size_t count = 0;
    for (const auto& c : clients_) {
        if (c.conn && c.conn->get_state() != Connection::State::Closed) ++count;
    }
    return count;
}

uint32_t TownServer::identity_for(const std::vector<Sender>& senders, int owner) {
    for (const auto& s : senders) {
        if (s.owner == owner) return s.id;
    }
    return 0;
}

void TownServer::connect_arena_events() {
    if (!world_) return;
    if (auto* events = find_events(world_.get())) {
        events->fired.connect([this](const FiredShot& shot) {
            for (auto& c : clients_) {
                if (!c.conn || c.conn->get_state() == Connection::State::Closed) continue;
                c.shots.put(identity_for(c.senders, shot.owner));
                c.shots.put(tick_ + 1);  // the tick being run
                c.shots.put(shot.at);
                c.shots.put(shot.velocity);
                c.shots.put(shot.life);
                c.shots.put(shot.team);
                c.shots.put(shot.bright);
                ++c.shot_count;
            }
        });
    }
}

void TownServer::reset_for_town_change() {
    town_ = town_index(*world_);
    for (auto& c : clients_) {
        c.senders.clear();
        c.last_status.clear();
        c.shots.clear();
        c.shot_count = 0;
        c.credit = 0;
        c.debt = 0;
        c.initial_sent = false;
    }
    connect_arena_events();
}

void TownServer::send_welcome(ClientSlot& client) const {
    if (!client.conn || !world_) return;
    send_session_welcome(*client.conn, {client.slot, player_slots_,
                                        world_->get_physics_ticks_per_second(), tick_});
}

void TownServer::send_join_catchup(ClientSlot& client) const {
    if (!client.conn || !world_) return;
    const auto& results = town_results(*world_);
    // Joining at tick 0/1 naturally degrades to zero catch-up messages.
    if (results.empty()) return;
    StateBuffer out;
    out.put(TownMsg::JoinCatchup);
    out.put(static_cast<uint16_t>(results.size()));
    for (const TownResult& r : results) put_town_result(out, r);
    client.conn->send(out.as_string_view(), Delivery::Reliable);
}

void TownServer::broadcast_town_cleared(const TownResult& result) {
    StateBuffer out;
    out.put(TownMsg::TownCleared);
    put_town_result(out, result);
    for (auto& c : clients_) {
        if (c.conn && c.conn->get_state() != Connection::State::Closed) {
            c.conn->send(out.as_string_view(), Delivery::Reliable);
        }
    }
}

bool TownServer::send_snapshot(ClientSlot& client, uint64_t tick) {
    if (!world_ || !client.conn) return false;
    if (client.initial_sent && client.sent_tick == tick) return true;
    const auto world_nodes = world_->get_nodes_in_group("vehicle_world");
    if (world_nodes.empty()) return true;

    const auto start = Clock::now();
    StateBuffer status;
    save_town_status(*world_, status);
    const bool status_changed = !client.last_status.same_bytes(status);

    const Unit own_unit = client.slot == 0 ? Unit::Local : Unit::Teammate;
    const auto vehicles = world_->get_nodes_in_group("vehicles");
    Vec2 origin{};
    for (Node* n : vehicles) {
        auto* body = as_controlled_vehicle(n);
        if (unit_type(*body) == own_unit) origin = body->position;
        const int owner = body->get_owner_id();
        if (!identity_for(client.senders, owner)) {
            client.senders.push_back({owner, client.next_id++, 0, 0.0, false});
        }
    }

    StateBuffer snapshot;
    std::vector<Record> records;
    for (auto& s : client.senders) {
        ControlledVehicle* body = nullptr;
        for (Node* n : vehicles) {
            auto* candidate = as_controlled_vehicle(n);
            if (candidate->get_owner_id() == s.owner) body = candidate;
        }
        const size_t offset = snapshot.size();
        if (!body) {
            snapshot.put(Change::Destroy);
            snapshot.put(s.id);
        } else {
            snapshot.put(s.known ? Change::Update : Change::Create);
            snapshot.put(s.id);
            if (!s.known) save_creation(snapshot, *body);
            put_input(snapshot, body->last_input);
            if (driver(*body)) {
                const auto order = compute_intent(*body);
                snapshot.put(order.valid);
                if (order.valid) snapshot.put(order.goal);
                snapshot.put(static_cast<int>(identity_for(client.senders, order.target)));
            }
            body->save_update(snapshot);
            const double distance = (body->position - origin).length();
            s.priority += 1.0 + 4.0 / (1.0 + distance / 100.0) + (tick - s.sent) * 0.1;
            if (unit_type(*body) == own_unit) s.priority += 1000.0;
        }
        records.push_back({offset, snapshot.size() - offset, s.owner, !s.known || !body, s.priority});
    }

    std::stable_sort(records.begin(), records.end(), [](const Record& a, const Record& b) {
        if (a.required != b.required) return a.required;
        return !a.required && a.priority > b.priority;
    });

    client.credit += options_.budget;
    const uint64_t paid = std::min(client.credit, client.debt);
    client.credit -= paid;
    client.debt -= paid;

    std::vector<Record> packet;
    size_t bytes = client.shots.size() + (status_changed ? status.size() : 0);
    bool has_lifecycle = false;
    for (const auto& record : records) {
        if (!record.required && bytes + record.length > client.credit) {
            stats_.deferred += records.size() - packet.size();
            break;
        }
        packet.push_back(record);
        bytes += record.length;
        if (record.required) has_lifecycle = true;
        for (auto& s : client.senders) {
            if (s.owner != record.owner) continue;
            s.known = true;
            s.priority = 0;
            s.sent = tick;
        }
    }
    if (bytes > client.credit) client.debt += bytes - client.credit;
    client.credit = bytes > client.credit ? 0 : client.credit - bytes;
    if (packet.size() == records.size()) client.credit = 0;

    std::erase_if(client.senders, [&](const Sender& s) {
        return std::none_of(vehicles.begin(), vehicles.end(), [&](Node* n) {
            return as_controlled_vehicle(n)->get_owner_id() == s.owner;
        });
    });

    const bool is_initial_sync = !client.initial_sent;
    StateBuffer out;
    out.put(TownMsg::Snapshot);
    SnapshotTiming timing;
    timing.tick = tick;
    client.inputs.report_arrival(timing);
    timing.write(out);
    out.put(static_cast<uint8_t>(is_initial_sync ? 1 : 0));
    out.put(static_cast<uint8_t>(status_changed ? 1 : 0));
    if (status_changed) {
        out.put_bytes(status.as_string_view().data(), status.size());
        client.last_status = std::move(status);
    }
    out.put(static_cast<uint16_t>(packet.size()));
    StateBuffer rec_buf;
    for (const auto& r : packet) {
        if (snapshot.copy_record(r.offset, r.length, rec_buf)) {
            out.put_bytes(rec_buf.as_string_view().data(), rec_buf.size());
        }
    }
    const bool has_shots = client.shot_count > 0;
    out.put(client.shot_count);
    if (has_shots && !client.shots.as_string_view().empty()) {
        out.put_bytes(client.shots.as_string_view().data(), client.shots.size());
    }
    client.shots.clear();
    client.shot_count = 0;

    const Delivery snap_delivery =
        (is_initial_sync || status_changed || has_lifecycle || has_shots)
            ? Delivery::Reliable
            : Delivery::Unreliable;
    client.conn->send(out.as_string_view(), snap_delivery);

    ++stats_.packets;
    stats_.bytes += out.size();
    stats_.peak_packet = std::max(stats_.peak_packet, out.size());
    stats_.save_us += micros(start);
    client.initial_sent = true;
    client.sent_tick = tick;
    return true;
}

void TownServer::step_tick() {
    if (!world_) return;

    std::vector<std::string> incoming;
    for (auto& c : clients_) {
        if (!c.conn) continue;
        incoming.clear();
        c.conn->poll(&incoming);
        for (const std::string& raw : incoming) {
            StateBuffer in;
            in.assign_bytes(raw);
            TownMsg type{};
            in.get(type);
            if (!in.ok() || type != TownMsg::Input) continue;
            uint64_t input_tick = 0;
            PlayerInput input;
            in.get(input_tick);
            if (!get_input(in, &input)) continue;
            StateBuffer checked;
            put_input(checked, input);
            if (!c.inputs.add(input_tick, checked, tick_ + 1)) ++late_commands_;
        }
        if (c.conn->get_state() == Connection::State::Closed) {
            c.conn.reset();
            c.inputs.clear();
        }
    }

    for (auto& c : clients_) {
        if (c.conn && !c.initial_sent) send_snapshot(c, tick_);
    }

    PlayerInput slot_inputs[2]{};
    for (auto& c : clients_) {
        if (c.slot < 0 || c.slot > 1) continue;
        if (StateBuffer* input = c.inputs.take(tick_ + 1)) get_input(*input, &slot_inputs[c.slot]);
    }

    apply_town_commands(*world_, slot_inputs[0], slot_inputs[1]);
    world_->advance(world_->get_physics_delta());
    world_->audio().clear_pending();
    ++tick_;

    const auto& results = town_results(*world_);
    while (broadcasted_results_ < results.size()) {
        broadcast_town_cleared(results[broadcasted_results_++]);
    }

    if (town_index(*world_) != town_) {
        reset_for_town_change();
        for (auto& c : clients_) {
            if (c.conn) send_snapshot(c, tick_);
        }
    }

    const unsigned hz = static_cast<unsigned>(world_->get_physics_ticks_per_second());
    send_phase_ += options_.send_hz;
    if (send_phase_ >= hz) {
        send_phase_ -= hz;
        for (auto& c : clients_) {
            if (c.conn) send_snapshot(c, tick_);
        }
    }
}

// --- TownClient ------------------------------------------------------------

TownClient::TownClient(std::unique_ptr<Connection> conn) : conn_(std::move(conn)) {}

TownClient::~TownClient() = default;

bool TownClient::is_connected() const {
    return conn_ && conn_->get_state() != Connection::State::Closed;
}

TownClient::Replica* TownClient::lookup(uint32_t id) {
    for (auto& r : replicas_) {
        if (r.id == id) return &r;
    }
    return nullptr;
}

bool TownClient::is_local_vehicle(const ControlledVehicle& body) const {
    const Unit u = unit_type(body);
    return (local_slot_ == 0 && u == Unit::Local) || (local_slot_ == 1 && u == Unit::Teammate);
}

void TownClient::forget_vehicles(SceneTree& client_tree) {
    replicas_.clear();
    if (auto* layer = static_cast<CosmeticLayer*>(client_tree.cosmetic_root)) {
        layer->forget_before(UINT64_MAX);
        while (layer->get_child_count()) layer->remove_child(layer->get_child(0));
    }
}

void TownClient::handle_welcome(SceneTree& client_tree, const SessionWelcome& welcome) {
    const bool re_welcome = welcomed_;
    welcomed_ = true;
    refused_ = false;
    local_slot_ = welcome.slot;
    unread_.clear();
    rollback_.reset(welcome.server_tick, kTownStartLead);
    settled_at_ = welcome.server_tick + kTownStartLead + kSettleTicks;
    forget_vehicles(client_tree);
    clear_town_results(client_tree);
    if (re_welcome) enter_replica_town(client_tree, 0);
}

void TownClient::poll_network(SceneTree& client_tree) {
    if (!conn_) return;
    std::vector<std::string> incoming;
    conn_->poll(&incoming);
    for (const std::string& raw : incoming) {
        if (is_session_message(raw)) {
            SessionWelcome welcome;
            const SessionMessage kind = read_session_message(raw, &welcome);
            if (kind == SessionMessage::Refused) refused_ = true;
            if (kind == SessionMessage::Welcome) handle_welcome(client_tree, welcome);
            continue;
        }

        StateBuffer in;
        in.assign_bytes(raw);
        TownMsg type{};
        in.get(type);
        if (!in.ok() || !welcomed_) continue;

        if (type == TownMsg::JoinCatchup) {
            uint16_t count = 0;
            in.get(count);
            for (uint16_t i = 0; i < count && in.ok(); ++i) {
                TownResult r;
                if (get_town_result(in, r)) record_town_result(client_tree, std::move(r));
            }
        } else if (type == TownMsg::TownCleared) {
            TownResult r;
            if (get_town_result(in, r)) record_town_result(client_tree, std::move(r));
        } else if (type == TownMsg::Snapshot) {
            SnapshotTiming timing;
            if (timing.read(in) && rollback_.on_snapshot(timing)) unread_.push_back({timing.tick, std::move(in)});
        }
    }
}

void TownClient::restore_snapshot(SceneTree& client_tree, uint64_t tick) {
    while (!unread_.empty() && unread_.front().tick < tick) unread_.pop_front();
    if (unread_.empty() || unread_.front().tick != tick) return;
    StateBuffer in = std::move(unread_.front().rest);
    unread_.pop_front();
    Trace* trace = client_tree.sim_trace;
    client_tree.sim_trace = nullptr;  // building a client's bots must not trace RNG draws
    if (!read_snapshot(client_tree, in, tick) && bad_snapshots_++ == 0) {
        std::fprintf(stderr, "town client: invalid snapshot at tick %llu\n", static_cast<unsigned long long>(tick));
    }
    client_tree.sim_trace = trace;
    // Any of them may have appeared or gone.
    for (auto& r : replicas_) {
        if (!r.brain) continue;
        Replica* target = lookup(static_cast<uint32_t>(r.intent.target));
        r.brain->track_received_target(target ? target->body : nullptr);
    }
}

bool TownClient::read_snapshot(SceneTree& client_tree, StateBuffer& in, uint64_t tick) {
    uint8_t initial_sync = 0;
    uint8_t has_status = 0;
    in.get(initial_sync);
    in.get(has_status);
    if (!in.ok()) return false;
    if (has_status) {
        StateBuffer status;
        if (!in.get_bytes(status)) return false;
        uint32_t next_town = 0;
        status.get(next_town);
        if (!status.ok()) return false;
        status.rewind();
        if (town_index(client_tree) != next_town) forget_vehicles(client_tree);
        if (!apply_town_status(client_tree, status, initial_sync != 0)) return false;
    }

    uint16_t record_count = 0;
    in.get(record_count);
    if (!in.ok()) return false;
    for (uint16_t i = 0; i < record_count; ++i) {
        StateBuffer record;
        if (!in.get_bytes(record) || !read_record(client_tree, record, tick)) return false;
    }
    if (!read_shots(client_tree, in)) return false;
    if (auto* layer = static_cast<CosmeticLayer*>(client_tree.cosmetic_root)) layer->forget_before(tick);
    return true;
}

bool TownClient::read_record(SceneTree& client_tree, StateBuffer& in, uint64_t tick) {
    Change change{};
    uint32_t id = 0;
    in.get(change);
    in.get(id);
    if (!in.ok()) return false;

    Replica* r = lookup(id);
    if (change == Change::Destroy) {
        if (!r) return false;
        if (auto* layer = static_cast<CosmeticLayer*>(client_tree.cosmetic_root)) layer->add_burst(r->drawn, 24);
        Node* player = r->body->get_parent();
        player->get_parent()->remove_child(player);
        std::erase_if(replicas_, [id](const Replica& row) { return row.id == id; });
        ++removes_;
        return true;
    }

    if (change == Change::Create) {
        if (r) return false;
        ControlledVehicle* body = create_replica(client_tree, in);
        if (!body) return false;
        r = &replicas_.emplace_back();
        r->body = body;
        r->id = id;
        r->brain = driver(*body);
        r->commands = static_cast<CommandController*>(body->get_parent()->get_node("Commands"));
        if (!r->commands) r->commands = body->get_parent()->add_child<CommandController>();
        body->smoother.decay_rate = is_local_vehicle(*body) ? kOwnSmoothing : kOthersSmoothing;
        if (!is_local_vehicle(*body)) body->smoother.snap_distance = kOthersSnapDistance;
        ++creates_;
    }

    PlayerInput input;
    if (!r || !get_input(in, &input)) return false;
    if (r->brain) {
        in.get(r->intent.valid);
        if (r->intent.valid) in.get(r->intent.goal);
        in.get(r->intent.target);
    }
    r->body->apply_update(in);
    if (r->brain) {
        r->brain->follow_received_order(*r->body, r->intent.valid, r->intent.goal);
        r->body->prediction_controller = r->brain;
    } else {
        r->commands->set_input(input);
        r->body->prediction_controller = r->commands;
    }
    // Shells are never predicted, so lower health is the first sign of a hit.
    const int health = r->body->get_health();
    if (change != Change::Create && health > 0 && health < r->received_health) {
        r->body->show_received_hit(r->received, tick);
    }
    r->received = tick;
    r->received_health = health;
    r->drawn = r->body->position;
    return in.ok();
}

bool TownClient::read_shots(SceneTree& client_tree, StateBuffer& in) {
    uint16_t count = 0;
    in.get(count);
    if (!in.ok() || count == 0) return in.ok();
    StateBuffer shots;
    if (!in.get_bytes(shots)) return false;
    auto* layer = static_cast<CosmeticLayer*>(client_tree.cosmetic_root);
    for (uint16_t i = 0; i < count; ++i) {
        uint32_t id = 0;
        FiredShot shot{};
        shots.get(id);
        shots.get(shot.tick);
        shots.get(shot.at);
        shots.get(shot.velocity);
        shots.get(shot.life);
        shots.get(shot.team);
        shots.get(shot.bright);
        if (!shots.ok()) return false;
        const Replica* shooter = lookup(id);
        if (!layer || (shooter && layer->was_shown(shooter->body, shot.tick))) continue;
        const uint64_t ahead = client_tree.present_tick - std::min(client_tree.present_tick, shot.tick);
        const double age = std::min(static_cast<double>(ahead) * client_tree.get_physics_delta(), 0.5);
        layer->add_shot(shot.at, shot.velocity, shot.life, shot.team, shot.bright, age);
        ++layer->late_shots;
    }
    return true;
}

void TownClient::collect_bodies(SceneTree&, std::vector<RollbackBody*>& bodies) {
    for (const Replica& r : replicas_) {
        if (r.body->visible) bodies.push_back(r.body);
    }
}

void TownClient::apply_local_input(SceneTree&, StateBuffer& input) {
    PlayerInput command;
    if (!get_input(input, &command)) return;
    for (Replica& r : replicas_) {
        if (is_local_vehicle(*r.body)) r.commands->set_input(command);
    }
}

void TownClient::send_input(uint64_t tick, const StateBuffer& input) {
    if (!conn_ || !conn_->is_connected()) return;
    StateBuffer msg;
    msg.put(TownMsg::Input);
    msg.put(tick);
    msg.append(input);
    conn_->send(msg.as_string_view(), Delivery::Unreliable);
}

InputLead::Pace TownClient::get_pace(uint64_t next_tick) const {
    return !playing_ || next_tick < settled_at_ ? InputLead::Pace::Still : InputLead::Pace::Moving;
}

void TownClient::advance_tick(SceneTree& client_tree) {
    poll_network(client_tree);
    Match* match = find_match(&client_tree);
    if (match) match->step_client(client_tree.get_physics_delta());
    if (welcomed_ && match) {
        playing_ = match->is_playing();
        StateBuffer input;
        put_input(input, client_tree.paused ? PlayerInput{} : collect_town_slot_input(client_tree, local_slot_));
        rollback_.advance(client_tree, input);
        for (Replica& r : replicas_) r.drawn = r.body->get_drawn_pose().position;
    }
    client_tree.finish_client_tick();
}

// --- TownNetSession --------------------------------------------------------

TownNetSession::TownNetSession() : MultiplayerSession("TownNetSession", "res://scenes/townsweep.scene", 2) {
    add_to_group("town_net_session");
}

TownServer* TownNetSession::server() const {
    return host() ? static_cast<TownServer*>(&host()->server()) : nullptr;
}

TownClient* TownNetSession::client() const { return static_cast<TownClient*>(match_client()); }

std::unique_ptr<MatchServer> TownNetSession::create_server(const SceneTree& host_tree, int slot_count) {
    auto server = std::make_unique<TownServer>();
    if (!server->start(host_tree, slot_count)) return nullptr;
    return server;
}

std::unique_ptr<MatchClient> TownNetSession::create_client(std::unique_ptr<Connection> conn) {
    return std::make_unique<TownClient>(std::move(conn));
}

void TownNetSession::on_match_entered(SceneTree&) {
    cosmetic_node_ = add_child<CosmeticLayer>();
    slot_hud_node_ = add_child<NetSlotStatus>(*this);
}

void TownNetSession::on_match_left(SceneTree& tree) {
    if (cosmetic_node_) {
        if (tree.cosmetic_root == cosmetic_node_) tree.cosmetic_root = nullptr;
        remove_child(cosmetic_node_);
        cosmetic_node_ = nullptr;
    }
    if (slot_hud_node_) {
        remove_child(slot_hud_node_);
        slot_hud_node_ = nullptr;
    }
}

TownNetSession* find_town_net_session(SceneTree* tree) {
    if (!tree) return nullptr;
    const auto list = tree->get_nodes_in_group("town_net_session");
    return list.empty() ? nullptr : static_cast<TownNetSession*>(list.front());
}

}  // namespace pocket

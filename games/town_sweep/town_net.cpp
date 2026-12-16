#include "game/town_net.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <utility>

#include "engine/net/virtual_connection.h"
#include "engine/online/server_session.h"
#include "engine/scene_file.h"
#include "game/common.h"

namespace pocket {
namespace {

using Clock = std::chrono::steady_clock;
double micros(Clock::time_point start) {
    return std::chrono::duration<double, std::micro>(Clock::now() - start).count();
}

enum class TownMsg : uint8_t { Welcome = 1, Input = 2, Snapshot = 3, TownCleared = 4, JoinCatchup = 5 };
enum class Change : uint8_t { Create = 0, Update = 1, Destroy = 2 };
enum class Unit : uint8_t { Local = 0, Teammate = 1, Spawn = 2 };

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

class NetSlotStatus final : public HudStatus {
public:
    NetSlotStatus(int slot, bool host)
        : HudStatus("NetSlotStatus"),
          text_(slot == 0 ? (host ? "YOU: P1 (HOST)" : "YOU: P1")
                          : (host ? "YOU: P2 (HOST)" : "YOU: P2")),
          summary_(slot == 0 ? "p1" : "p2") {}

    std::string hud_text() const override { return text_; }
    std::string summary_text() const override { return summary_; }

private:
    std::string text_;
    std::string summary_;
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
                c.shots.put(shot.tick);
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
    StateBuffer out;
    out.put(TownMsg::Welcome);
    out.put(static_cast<uint8_t>(client.slot));
    out.put(static_cast<uint16_t>(world_->get_physics_ticks_per_second()));
    out.put(tick_);
    out.put(static_cast<uint8_t>(player_slots_));
    client.conn->send(out.as_string_view(), Delivery::Reliable);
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
            snapshot.put(body->last_input.turn);
            snapshot.put(body->last_input.drive);
            snapshot.put(body->last_input.fire);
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
    out.put(tick);
    out.put(client.next_unacked_input_tick);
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
            TimedInput ti;
            in.get(ti.client_tick);
            in.get(ti.input.turn);
            in.get(ti.input.drive);
            in.get(ti.input.fire);
            if (!in.ok()) continue;
            if (c.input_queue.size() >= 6) c.input_queue.pop_front();
            c.input_queue.push_back(ti);
        }
        if (c.conn->get_state() == Connection::State::Closed) {
            c.conn.reset();
            c.last_input = {};
            c.input_queue.clear();
        }
    }

    for (auto& c : clients_) {
        if (c.conn && !c.initial_sent) send_snapshot(c, tick_);
    }

    PlayerInput slot_inputs[2]{};
    for (auto& c : clients_) {
        if (c.slot < 0 || c.slot > 1) continue;
        if (!c.conn) {
            slot_inputs[c.slot] = {};
            continue;
        }
        if (!c.input_queue.empty()) {
            const TimedInput ti = c.input_queue.front();
            c.input_queue.pop_front();
            c.last_input = ti.input;
            c.next_unacked_input_tick = std::max(c.next_unacked_input_tick, ti.client_tick + 1);
        }
        slot_inputs[c.slot] = c.last_input;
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

TownClient::TownClient(std::unique_ptr<Connection> conn, ReplicationOptions options)
    : conn_(std::move(conn)), options_(options) {}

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

bool TownClient::apply_record(SceneTree& client_tree, StateBuffer& in, uint64_t tick) {
    Change change{};
    uint32_t id = 0;
    in.get(change);
    in.get(id);
    if (!in.ok()) return false;

    Replica* r = lookup(id);
    if (change == Change::Destroy) {
        if (!r) return false;
        if (auto* layer = static_cast<CosmeticLayer*>(client_tree.cosmetic_root)) {
            layer->add_burst(r->body->position, 24);
        }
        Node* player = r->body->get_parent();
        player->get_parent()->remove_child(player);
        std::erase_if(replicas_, [id](const Replica& row) { return row.id == id; });
        ++stats_.removes;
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
        ++stats_.creates;
    }

    if (!r || !in.ok()) return false;
    in.get(r->input.turn);
    in.get(r->input.drive);
    in.get(r->input.fire);
    if (r->brain) {
        in.get(r->intent.valid);
        if (r->intent.valid) in.get(r->intent.goal);
        in.get(r->intent.target);
    }
    r->received = tick;
    r->updated = true;
    r->body->apply_update(in);
    r->received_position = r->body->position;
    r->latest.clear();
    r->body->save_prediction(r->latest);
    return in.ok();
}

bool TownClient::handle_snapshot(SceneTree& client_tree, StateBuffer& in) {
    uint64_t server_tick = 0;
    uint64_t next_unacked = 0;
    uint8_t initial_sync = 0;
    uint8_t has_status = 0;
    in.get(server_tick);
    in.get(next_unacked);
    in.get(initial_sync);
    in.get(has_status);
    if (!in.ok()) return false;
    if (!reset_pending_ && server_tick < last_server_tick_) return true;
    reset_pending_ = false;

    const auto start = Clock::now();
    if (has_status) {
        StateBuffer status_buf;
        if (!in.get_bytes(status_buf)) return false;
        uint32_t next_town = 0;
        status_buf.get(next_town);
        if (!status_buf.ok()) return false;
        status_buf.rewind();
        if (town_index(client_tree) != next_town) {
            replicas_.clear();
            if (auto* layer = static_cast<CosmeticLayer*>(client_tree.cosmetic_root)) {
                layer->forget_shots_before(UINT64_MAX);
                while (layer->get_child_count()) layer->remove_child(layer->get_child(0));
            }
        }
        if (!apply_town_status(client_tree, status_buf, initial_sync != 0)) return false;
    }

    uint16_t record_count = 0;
    in.get(record_count);
    if (!in.ok()) return false;

    Trace* trace = client_tree.sim_trace;
    client_tree.sim_trace = nullptr;
    for (uint16_t i = 0; i < record_count; ++i) {
        StateBuffer rec_buf;
        if (!in.get_bytes(rec_buf) || !apply_record(client_tree, rec_buf, server_tick)) {
            client_tree.sim_trace = trace;
            return false;
        }
    }
    client_tree.sim_trace = trace;

    uint16_t shot_count = 0;
    in.get(shot_count);
    if (!in.ok()) return false;
    if (shot_count > 0) {
        StateBuffer shots_buf;
        if (!in.get_bytes(shots_buf)) return false;
        auto* layer = static_cast<CosmeticLayer*>(client_tree.cosmetic_root);
        const double dt = client_tree.get_physics_delta();
        for (uint16_t i = 0; i < shot_count; ++i) {
            uint32_t id = 0;
            FiredShot shot{};
            shots_buf.get(id);
            shots_buf.get(shot.tick);
            shots_buf.get(shot.at);
            shots_buf.get(shot.velocity);
            shots_buf.get(shot.life);
            shots_buf.get(shot.team);
            shots_buf.get(shot.bright);
            if (!shots_buf.ok()) return false;
            const auto* shooter = lookup(id);
            if (!layer || (shooter && layer->was_shown(shooter->body, shot.tick))) continue;
            const uint64_t ahead_ticks =
                client_tree.present_tick > shot.tick ? (client_tree.present_tick - shot.tick) : 0;
            const double age = std::clamp(static_cast<double>(ahead_ticks) * dt, 0.0, 0.5);
            layer->add_shot(shot.at, shot.velocity, shot.life, shot.team, shot.bright, age);
            ++layer->late_shots;
        }
    }

    if (auto* layer = static_cast<CosmeticLayer*>(client_tree.cosmetic_root)) {
        layer->forget_shots_before(server_tick);
    }

    last_server_tick_ = server_tick;
    ticks_since_snapshot_ = 0;
    estimated_server_tick_ = server_tick;
    next_unacked_input_tick_ = next_unacked;
    for (const auto& r : replicas_) {
        if (is_local_vehicle(*r.body) && r.updated) {
            local_acked_tick_ = next_unacked;
        }
    }
    while (!input_history_.empty() && input_history_.front().client_tick < local_acked_tick_) {
        input_history_.pop_front();
    }

    stats_.restore_us += micros(start);
    return true;
}

void TownClient::poll_network(SceneTree& client_tree) {
    if (!conn_) return;
    std::vector<std::string> incoming;
    conn_->poll(&incoming);
    for (const std::string& raw : incoming) {
        StateBuffer in;
        in.assign_bytes(raw);
        TownMsg type{};
        in.get(type);
        if (!in.ok()) continue;

        if (type == TownMsg::Welcome) {
            uint8_t slot = 0;
            uint16_t tick_rate = 60;
            uint64_t srv_tick = 0;
            uint8_t p_slots = 2;
            in.get(slot);
            in.get(tick_rate);
            in.get(srv_tick);
            in.get(p_slots);
            if (!in.ok()) continue;

            const bool re_welcome = welcomed_;
            welcomed_ = true;
            reset_pending_ = true;
            local_slot_ = static_cast<int>(slot);
            player_slots_ = static_cast<int>(p_slots);
            replicas_.clear();
            input_history_.clear();
            last_server_tick_ = srv_tick;
            estimated_server_tick_ = srv_tick;
            ticks_since_snapshot_ = 0;
            next_input_tick_ = 0;
            next_unacked_input_tick_ = 0;
            local_acked_tick_ = 0;
            local_predicted_through_ = 0;
            if (auto* layer = static_cast<CosmeticLayer*>(client_tree.cosmetic_root)) {
                layer->forget_shots_before(UINT64_MAX);
                while (layer->get_child_count()) layer->remove_child(layer->get_child(0));
            }
            clear_town_results(client_tree);
            if (re_welcome) enter_replica_town(client_tree, 0);
        } else if (type == TownMsg::JoinCatchup && welcomed_) {
            uint16_t count = 0;
            in.get(count);
            for (uint16_t i = 0; i < count && in.ok(); ++i) {
                TownResult r;
                if (get_town_result(in, r)) record_town_result(client_tree, std::move(r));
            }
        } else if (type == TownMsg::TownCleared && welcomed_) {
            TownResult r;
            if (get_town_result(in, r)) record_town_result(client_tree, std::move(r));
        } else if (type == TownMsg::Snapshot && welcomed_) {
            handle_snapshot(client_tree, in);
        }
    }
}

void TownClient::predict(SceneTree& client_tree) {
    const auto start = Clock::now();
    const bool corrections = std::any_of(replicas_.begin(), replicas_.end(),
                                         [](const Replica& r) { return r.updated; });
    Vec2 origin{};
    for (const auto& r : replicas_) {
        if (is_local_vehicle(*r.body)) origin = r.received_position;
    }

    bool refresh = corrections;
    bool local_reset = false;
    uint64_t remote_first = estimated_server_tick_;
    for (auto& r : replicas_) {
        const bool is_local = is_local_vehicle(*r.body);
        const bool distant =
            unit_type(*r.body) == Unit::Spawn && (r.received_position - origin).length() > options_.radius;
        const unsigned previous_rate = r.rate;
        r.rate = 1;
        if (options_.policy == PredictionPolicy::Local && !is_local) r.rate = 0;
        if (distant && options_.policy == PredictionPolicy::Distance) r.rate = 0;
        if (distant && options_.policy == PredictionPolicy::Reduced) r.rate = 2;

        if (r.updated || (previous_rate && !r.rate) ||
            (corrections && options_.rewind_all && r.rate != 0)) {
            if (!r.updated) {
                refresh = true;
                r.latest.rewind();
                r.body->restore_prediction(r.latest);
            }
            r.through = r.received;
            if (is_local) local_reset = true;
            if (r.brain && options_.use_intent) {
                r.brain->follow_received_order(*r.body, r.intent.valid, r.intent.goal);
                r.body->prediction_controller = r.brain;
                if (r.intent.valid) ++stats_.orders;
            } else {
                r.commands->set_input(r.input);
                r.body->prediction_controller = r.commands;
            }
            r.updated = false;
            if (r.rate) ++stats_.rewinds;
        }
        if (r.brain) {
            Replica* target = lookup(r.intent.target);
            r.brain->track_received_target(target ? target->body : nullptr);
        }
        if (!is_local && r.rate != 0) remote_first = std::min(remote_first, r.through);
    }

    if (local_reset) local_predicted_through_ = local_acked_tick_;

    if (refresh) {
        client_tree.physics_space().finish_corrections();
        size_t saved = 0;
        for (const auto& r : replicas_) saved += r.latest.size();
        stats_.checkpoint_bytes = std::max(stats_.checkpoint_bytes, saved);
    }
    stats_.restore_us += micros(start);

    const auto predict_start = Clock::now();
    const double dt = client_tree.get_physics_delta();
    const int64_t unacked_offset =
        static_cast<int64_t>(next_input_tick_) - 1 - static_cast<int64_t>(local_acked_tick_);
    client_tree.present_tick =
        last_server_tick_ + static_cast<uint64_t>(std::max<int64_t>(0, unacked_offset));

    // Step remote replicas (enemies and teammates) across the estimated server horizon.
    std::vector<Node*> group;
    for (unsigned rate : {2u, 1u}) {
        for (uint64_t end = remote_first + 1; end <= estimated_server_tick_; ++end) {
            group.clear();
            for (auto& r : replicas_) {
                if (is_local_vehicle(*r.body)) continue;
                if (r.rate != rate || end < r.through + rate || !r.body->visible) continue;
                group.push_back(r.body);
                r.through = end;
            }
            if (group.empty()) continue;
            stats_.steps += group.size();
            if (rate == 2) stats_.half_steps += group.size();
            client_tree.tick_role =
                end == estimated_server_tick_ ? TickRole::Present : TickRole::Repredicted;
            client_tree.step_prediction_group(group, end - 1, dt * rate);
        }
    }

    // Step local player's vehicle across unacked inputs from local_predicted_through_.
    Replica* local_replica = nullptr;
    for (auto& r : replicas_) {
        if (is_local_vehicle(*r.body) && r.body->visible) {
            local_replica = &r;
            break;
        }
    }
    if (local_replica && local_replica->rate != 0) {
        std::vector<Node*> local_group{local_replica->body};
        for (size_t i = 0; i < input_history_.size(); ++i) {
            const TimedInput& ti = input_history_[i];
            if (ti.client_tick < local_predicted_through_) continue;
            local_replica->commands->set_input(ti.input);
            const bool is_present = (i + 1 == input_history_.size());
            client_tree.tick_role = is_present ? TickRole::Present : TickRole::Repredicted;
            const uint64_t step_tick =
                ti.client_tick >= local_acked_tick_
                    ? last_server_tick_ + (ti.client_tick - local_acked_tick_)
                    : last_server_tick_;
            client_tree.step_prediction_group(local_group, step_tick, dt);
            ++stats_.steps;
            ++local_replica->through;
            local_predicted_through_ = ti.client_tick + 1;
        }
    }

    client_tree.tick_role = TickRole::Live;
    stats_.predict_us += micros(predict_start);
}

void TownClient::advance_tick(SceneTree& client_tree) {
    const auto start_time = Clock::now();
    const double before = stats_.restore_us + stats_.predict_us;

    poll_network(client_tree);
    if (!welcomed_) {
        if (auto* match = find_match(&client_tree)) match->step_client(client_tree.get_physics_delta());
        client_tree.finish_client_tick();
        return;
    }

    const PlayerInput local_input =
        client_tree.paused ? PlayerInput{} : collect_town_slot_input(client_tree, local_slot_);
    if (conn_ && conn_->is_connected()) {
        StateBuffer msg;
        msg.put(TownMsg::Input);
        msg.put(next_input_tick_);
        msg.put(local_input.turn);
        msg.put(local_input.drive);
        msg.put(local_input.fire);
        conn_->send(msg.as_string_view(), Delivery::Unreliable);
    }
    if (input_history_.size() >= 64) input_history_.pop_front();
    input_history_.push_back({next_input_tick_, local_input});
    ++next_input_tick_;

    ticks_since_snapshot_ = std::min<uint64_t>(ticks_since_snapshot_ + 1, 12);
    estimated_server_tick_ = last_server_tick_ + ticks_since_snapshot_;

    if (auto* match = find_match(&client_tree)) {
        match->step_client(client_tree.get_physics_delta());
        predict(client_tree);
    }
    client_tree.finish_client_tick();

    const double rollback = stats_.restore_us + stats_.predict_us - before;
    stats_.worst_rollback_us = std::max(stats_.worst_rollback_us, rollback);
    stats_.worst_us = std::max(stats_.worst_us, micros(start_time));
}

// --- TownNetSession --------------------------------------------------------

void TownNetSession::enter_match(SceneTree& tree) {
    leave_match(tree);

    ServerSession* room = tree.server_session;
    if (!room) return;

    if (room->get_mode() == ServerSession::Mode::Hosting) {
        if (room->get_members().size() < 2) return;
        room->set_host_scene("res://scenes/townsweep.scene");

        auto server = std::make_unique<TownServer>();
        if (!server->start(tree, 2)) return;

        ConnectionPair local_pair = create_virtual_connection_pair();
        server->add_client(0, std::move(local_pair.a));

        for (const RoomMember& m : room->get_members()) {
            if (m.is_host) continue;
            if (auto peer_conn = room->open_peer_game_connection(m.player_id)) {
                server->add_client(1, std::move(peer_conn));
                break;
            }
        }

        cosmetic_node_ = add_child<CosmeticLayer>();
        slot_hud_node_ = add_child<NetSlotStatus>(0, true);
        server_ = std::move(server);
        client_ = std::make_unique<TownClient>(std::move(local_pair.b));
        tree.tick_driver = this;
        return;
    }

    if (room->get_mode() == ServerSession::Mode::Joined &&
        room->get_active_room_scene() == "res://scenes/townsweep.scene") {
        auto host_conn = room->open_host_game_connection();
        if (!host_conn) return;
        cosmetic_node_ = add_child<CosmeticLayer>();
        slot_hud_node_ = add_child<NetSlotStatus>(1, false);
        client_ = std::make_unique<TownClient>(std::move(host_conn));
        tree.tick_driver = this;
    }
}

void TownNetSession::leave_match(SceneTree& tree) {
    if (tree.tick_driver == this) tree.tick_driver = nullptr;
    client_.reset();
    server_.reset();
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

void TownNetSession::advance_input_tick(SceneTree& tree) {
    if (tree.server_session) tree.server_session->pump_connections();
    if (server_ && tree.server_session) {
        for (const std::string& pid : tree.server_session->take_join_match_requests()) {
            if (auto peer_conn = tree.server_session->open_peer_game_connection(pid)) {
                server_->add_client(1, std::move(peer_conn));
            }
        }
    }
    if (server_) server_->step_tick();
    if (client_) client_->advance_tick(tree);
}

TownNetSession* find_town_net_session(SceneTree* tree) {
    if (!tree) return nullptr;
    const auto list = tree->get_nodes_in_group("town_net_session");
    return list.empty() ? nullptr : static_cast<TownNetSession*>(list.front());
}

}  // namespace pocket

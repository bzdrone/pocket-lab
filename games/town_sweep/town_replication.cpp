#include "game/town_replication.h"

#include <algorithm>
#include <chrono>
#include <cstdio>

#include "engine/scene_file.h"
#include "game/common.h"
#include "game/town_session.h"

namespace pocket {
namespace {

using Clock = std::chrono::steady_clock;
double micros(Clock::time_point start) {
    return std::chrono::duration<double, std::micro>(Clock::now() - start).count();
}

enum class Change : uint8_t { Create, Update, Destroy };
enum class Unit : uint8_t { Local, Teammate, Spawn };

Unit unit_type(const ControlledVehicle& body) {
    if (body.is_in_group("wingman")) return Unit::Teammate;
    if (body.is_in_group("players")) return Unit::Local;
    return Unit::Spawn;
}

BotVehicleController* driver(ControlledVehicle& body) {
    if (unit_type(body) == Unit::Local) return nullptr;
    Node* controller = unit_type(body) == Unit::Teammate
        ? body.get_parent()->get_parent()->get_node("WingmanInput")
        : body.get_parent()->get_node("Controller");
    return static_cast<BotVehicleController*>(controller);
}

MovementIntent intent(ControlledVehicle& body) {
    MovementIntent order;
    if (auto* brain = driver(body)) {
        const auto& route = brain->get_active_path().waypoints;
        order.valid = !route.empty();
        if (order.valid) order.goal = route.back();
        if (const auto* other = as_controlled_vehicle(body.nearest_opponent())) order.target = other->get_owner_id();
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

}  // namespace

void apply_smoothing(ControlledVehicle& body, const SmoothingOptions& options) {
    if (!options.on) return;
    body.smoother.decay_rate = unit_type(body) == Unit::Local ? options.own_rate : options.remote_rate;
}

bool TownReplication::start(SceneTree& client, bool wingman) {
    *this = TownReplication(options_);
    server_ = std::make_unique<SceneTree>(client.get_physics_ticks_per_second());
    server_->res_root = client.res_root;
    server_->registry = client.registry;
    // Use the same crew setup, but the outer driver supplies both commands.
    server_->get_root()->add_child<TownSession>(wingman, AgreedStep::Normal);
    server_->tick_driver = nullptr;
    SceneError error;
    if (!server_->change_scene_now("res://scenes/townsweep.scene", &error)) {
        std::fprintf(stderr, "replication: %s\n", error.to_string().c_str());
        return false;
    }
    return true;
}

uint32_t TownReplication::identity(int owner) const {
    for (const auto& s : senders_) if (s.owner == owner) return s.id;
    return 0;
}

TownReplication::Replica* TownReplication::lookup(uint32_t id) {
    for (auto& r : replicas_) if (r.id == id) return &r;
    return nullptr;
}

bool TownReplication::receive(SceneTree& client, const StateBuffer& snapshot, const Record& record, uint64_t tick) {
    StateBuffer in;
    if (!snapshot.copy_record(record.offset, record.length, in)) return false;
    Change change{};
    uint32_t id = 0;
    in.get(change);
    in.get(id);
    Replica* r = lookup(id);
    if (change == Change::Destroy) {
        if (!r) return false;
        auto* layer = static_cast<CosmeticLayer*>(client.cosmetic_root);
        if (layer) layer->add_burst(r->body->get_drawn_pose().position, 24);
        Node* player = r->body->get_parent();
        player->get_parent()->remove_child(player);
        std::erase_if(replicas_, [id](const Replica& row) { return row.id == id; });
        ++stats_.removes;
        return true;
    }
    if (change == Change::Create) {
        if (r) return false;
        ControlledVehicle* body = create_replica(client, in);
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
    const uint64_t previous = r->received;
    r->received = tick;
    r->updated = true;
    r->body->apply_update(in);
    // Shells are never predicted, so lower health is the first sign of a hit.
    const int health = r->body->get_health();
    if (change != Change::Create && health > 0 && health < r->received_health) {
        r->body->show_received_hit(previous, tick);
    }
    r->received_health = health;
    r->received_position = r->body->position;
    r->poses.add(tick, r->body->get_pose(), r->body->respawned);
    r->latest.clear();
    r->body->save_prediction(r->latest);
    return in.ok();
}

bool TownReplication::send(SceneTree& client, uint64_t tick) {
    const auto world = server_->get_nodes_in_group("vehicle_world");
    if (world.empty()) return true;  // between tour stops
    if (!started_ || town_index(*server_) != town_) {
        town_ = town_index(*server_);
        if (auto* layer = static_cast<CosmeticLayer*>(client.cosmetic_root)) {
            layer->forget_before(UINT64_MAX);
            while (layer->get_child_count()) layer->remove_child(layer->get_child(0));
        }
        replicas_.clear();
        senders_.clear();
        last_status_.clear();
        shots_.clear();
        shot_count_ = 0;
        // Each layout owns its events. Keep confirmed fire even when the
        // shooter is held on the client or its next update is deferred.
        if (auto* events = find_events(server_.get())) {
            events->fired.connect([this](const FiredShot& shot) {
                shots_.put(identity(shot.owner));
                shots_.put(shot.tick);
                shots_.put(shot.at);
                shots_.put(shot.velocity);
                shots_.put(shot.life);
                shots_.put(shot.team);
                shots_.put(shot.bright);
                ++shot_count_;
            });
        }
    }
    const auto start = Clock::now();
    StateBuffer status;
    save_town_status(*server_, status);
    const bool changed = !last_status_.same_bytes(status);
    const auto vehicles = server_->get_nodes_in_group("vehicles");
    Vec2 origin{};
    for (Node* n : vehicles) {
        auto* body = as_controlled_vehicle(n);
        if (unit_type(*body) == Unit::Local) origin = body->position;
        const int owner = body->get_owner_id();
        if (!identity(owner)) senders_.push_back({owner, next_id_++});
    }

    StateBuffer snapshot;
    std::vector<Record> records;
    for (auto& s : senders_) {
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
                const auto order = unit_type(*body) == Unit::Teammate ? agreed_order_ : intent(*body);
                snapshot.put(order.valid);
                if (order.valid) snapshot.put(order.goal);
                snapshot.put(static_cast<int>(identity(order.target)));
            }
            body->save_update(snapshot);
            const double distance = (body->position - origin).length();
            s.priority += 1.0 + 4.0 / (1.0 + distance / 100.0) + (tick - s.sent) * 0.1;
        }
        records.push_back({offset, snapshot.size() - offset, s.owner, !s.known || !body, s.priority});
    }
    std::stable_sort(records.begin(), records.end(), [](const Record& a, const Record& b) {
        if (a.required != b.required) return a.required;
        return !a.required && a.priority > b.priority;
    });

    // Lifecycle records are reliable. A burst borrows from future send slots.
    // Ordinary records can accumulate enough credit to fit a large update.
    credit_ += options_.budget;
    const auto paid = std::min(credit_, debt_);
    credit_ -= paid;
    debt_ -= paid;
    std::vector<Record> packet;
    size_t bytes = shots_.size() + (changed ? status.size() : 0);
    for (const auto& record : records) {
        if (!record.required && bytes + record.length > credit_) {
            // Reserve credit for the highest priority omitted record.
            stats_.deferred += records.size() - packet.size();
            break;
        }
        packet.push_back(record);
        bytes += record.length;
        for (auto& s : senders_) {
            if (s.owner != record.owner) continue;
            s.known = true;
            s.priority = 0;
            s.sent = tick;
        }
    }
    if (bytes > credit_) debt_ += bytes - credit_;
    credit_ = bytes > credit_ ? 0 : credit_ - bytes;
    if (packet.size() == records.size()) credit_ = 0;
    std::erase_if(senders_, [&](const Sender& s) {
        return std::none_of(vehicles.begin(), vehicles.end(), [&](Node* n) {
            return as_controlled_vehicle(n)->get_owner_id() == s.owner;
        });
    });
    ++stats_.packets;
    stats_.bytes += bytes;
    stats_.peak_packet = std::max(stats_.peak_packet, bytes);
    stats_.save_us += micros(start);
    const auto receive_start = Clock::now();
    if (changed) {
        if (!apply_town_status(client, status)) return false;
        last_status_ = std::move(status);
    }
    // Only selected offsets cross into the receiver. No server node is retained.
    Trace* trace = client.sim_trace;
    client.sim_trace = nullptr;  // constructing client bots must not trace RNG draws
    for (const auto& record : packet) {
        if (!receive(client, snapshot, record, tick)) {
            client.sim_trace = trace;
            return false;
        }
    }
    client.sim_trace = trace;
    auto* layer = static_cast<CosmeticLayer*>(client.cosmetic_root);
    for (unsigned i = 0; i < shot_count_; ++i) {
        uint32_t id{};
        FiredShot shot{};
        shots_.get(id);
        shots_.get(shot.tick);
        shots_.get(shot.at);
        shots_.get(shot.velocity);
        shots_.get(shot.life);
        shots_.get(shot.team);
        shots_.get(shot.bright);
        if (!shots_.ok()) return false;
        const auto* shooter = lookup(id);
        if (!layer || (shooter && layer->was_shown(shooter->body, shot.tick))) continue;
        const double age = static_cast<double>(client.present_tick - shot.tick) * client.get_physics_delta();
        layer->add_shot(shot.at, shot.velocity, shot.life, shot.team, shot.bright, age);
        ++layer->late_shots;
    }
    shot_count_ = 0;
    shots_.clear();
    if (layer) layer->forget_before(tick);
    stats_.restore_us += micros(receive_start);
    return true;
}

void TownReplication::predict(SceneTree& client, uint64_t present, const SmoothingOptions& smoothing) {
    const auto start = Clock::now();
    const bool corrections = std::any_of(replicas_.begin(), replicas_.end(),
                                         [](const Replica& r) { return r.updated; });
    Vec2 origin{};
    for (const auto& r : replicas_) if (unit_type(*r.body) == Unit::Local) origin = r.received_position;

    bool refresh = corrections;
    uint64_t first = present;
    uint64_t retain = present;
    for (auto& r : replicas_) {
        const auto type = unit_type(*r.body);
        const bool distant = type == Unit::Spawn && (r.received_position - origin).length() > options_.radius;
        const unsigned previous_rate = r.rate;
        r.rate = 1;
        if (options_.policy == PredictionPolicy::Local && type != Unit::Local) r.rate = 0;
        if (distant && options_.policy == PredictionPolicy::Distance) r.rate = 0;
        if (distant && options_.policy == PredictionPolicy::Reduced) r.rate = 2;
        if (type == Unit::Local) retain = r.received;
        if (r.updated || (previous_rate && !r.rate) || (corrections && options_.rewind_all && r.rate != 0)) {
            if (!r.updated) {
                refresh = true;
                r.latest.rewind();
                r.body->restore_prediction(r.latest);
            }
            r.through = r.received;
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
        if (r.rate != 0) first = std::min(first, r.through);
    }
    if (refresh) {
        client.physics_space().finish_corrections();
        size_t saved = 0;
        for (const auto& r : replicas_) saved += r.latest.size();
        stats_.checkpoint_bytes = std::max(stats_.checkpoint_bytes, saved);
    }
    while (history_.size() > present - retain) history_.pop_front();
    stats_.restore_us += micros(start);

    const auto predict_start = Clock::now();
    const double dt = client.get_physics_delta();
    for (auto& r : replicas_) {
        apply_smoothing(*r.body, smoothing);
        if (is_interpolated(r)) {
            r.body->smoother.stop_tracking();
            continue;
        }
        // Otherwise a vehicle that isn't predicted moves in snapshot steps.
        if (r.rate == 0 || !r.body->visible) r.body->smoother.snap();
        if (r.rate == 0) r.body->respawned = true;  // it has no speed to work back from
        r.body->reach_tick(r.through);
    }
    std::vector<Node*> group;
    // Each pass holds the other group still. An odd trailing tick waits
    // until a complete half-rate step is available.
    for (unsigned rate : {2u, 1u}) {
        for (uint64_t end = first + 1; end <= present; ++end) {
            group.clear();
            for (auto& r : replicas_) {
                if (r.rate != rate || end < r.through + rate || !r.body->visible) continue;
                if (unit_type(*r.body) == Unit::Local) {
                    r.commands->set_input(history_[end - 1 - retain]);
                }
                group.push_back(r.body);
                r.through = end;
            }
            if (group.empty()) continue;
            stats_.steps += group.size();
            if (rate == 2) stats_.half_steps += group.size();
            client.tick_role = end == present ? TickRole::Present : TickRole::Repredicted;
            client.step_prediction_group(group, end - 1, dt * rate);
            for (Node* node : group) {
                as_controlled_vehicle(node)->reach_tick(end);
            }
        }
    }
    for (auto& r : replicas_) {
        if (!is_interpolated(r)) r.body->finish_timeline(r.through);
    }
    client.tick_role = TickRole::Live;
    stats_.predict_us += micros(predict_start);
}

void TownReplication::present(SceneTree& client, uint64_t present, std::optional<double> render_tick) {
    if (!options_.interpolate && !render_tick) return;
    // The view of received poses runs on the client's own clock, so uneven
    // arrival doesn't reach the screen. It waits rather than going back if
    // the lag grows.
    const unsigned hz = client.get_physics_ticks_per_second();
    const unsigned delay = options_.interp_delay ? options_.interp_delay : (2 * hz + options_.send_hz - 1) / options_.send_hz;
    const double now = static_cast<double>(present) + client.get_physics_interpolation_fraction();
    view_tick_ = std::max(view_tick_, now - static_cast<double>(lag_ + delay));
    for (auto& r : replicas_) {
        Replica::View view = Replica::View::Simulated;
        VisualPose pose = r.body->get_pose();
        if (is_interpolated(r)) {
            view = Replica::View::Snapshots;
            pose = r.poses.sample(view_tick_);
            ++stats_.views;
            if (view_tick_ > static_cast<double>(r.poses.get_newest_tick())) ++stats_.held_views;
        } else if (render_tick) {
            // A half-rate step ends only every second tick. One tick further
            // back there is always a complete step to draw from.
            if (r.rate == 2) view = Replica::View::HalfRate;
            pose = r.body->tick_poses.sample(*render_tick - (r.rate == 2 ? 1 : 0));
        }
        if (r.view != Replica::View::None && r.view != view) r.body->smoother.carry(r.drawn_from, pose);
        if (view == Replica::View::Snapshots || render_tick) r.body->view_pose = pose;
        else r.body->view_pose.reset();
        r.drawn_from = pose;
        r.view = view;
    }
}

void TownReplication::advance(SceneTree& client, TownSession& session) {
    if (client.paused) {
        client.finish_client_tick();
        return;
    }
    const auto start_time = Clock::now();
    const double before = stats_.restore_us + stats_.predict_us;
    const auto local = session.collect_local();
    const auto remote = session.collect_remote();
    MovementIntent order;
    for (Node* node : server_->get_nodes_in_group("wingman")) order = intent(*as_controlled_vehicle(node));
    pending_orders_.push_back(order);
    session.pending_.push_back({local, remote});
    history_.push_back(local);
    client.present_tick = session.local_tick_++;
    if (!started_) {
        if (!send(client, 0)) { client.quit(); return; }
        started_ = true;
    }
    const unsigned hz = server_->get_physics_ticks_per_second();
    for (unsigned count = session.agreed_steps(); count && !session.pending_.empty(); --count) {
        const auto inputs = session.pending_.front();
        session.pending_.pop_front();
        agreed_order_ = pending_orders_.front();
        pending_orders_.pop_front();
        apply_town_commands(*server_, inputs[0], inputs[1]);
        server_->sim_trace = client.sim_trace;
        server_->advance(server_->get_physics_delta());
        server_->audio().clear_pending();
        server_->sim_trace = nullptr;
        ++session.agreed_tick_;
        send_phase_ += options_.send_hz;
        if (send_phase_ >= hz) {
            send_phase_ -= hz;
            lag_ = std::max(lag_, session.local_tick_ - session.agreed_tick_);
            if (!send(client, session.agreed_tick_)) {
                std::fprintf(stderr, "replication: invalid update at tick %llu\n",
                             static_cast<unsigned long long>(session.agreed_tick_));
                client.quit();
                return;
            }
        }
    }
    if (auto* match = find_match(&client)) {
        match->step_client(client.get_physics_delta());
        predict(client, session.local_tick_, session.smoothing_);
    }
    client.finish_client_tick();
    const double rollback = stats_.restore_us + stats_.predict_us - before;
    stats_.worst_rollback_us = std::max(stats_.worst_rollback_us, rollback);
    stats_.worst_us = std::max(stats_.worst_us, micros(start_time));
}

}  // namespace pocket

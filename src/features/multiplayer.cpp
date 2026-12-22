#include "features/multiplayer.h"

#include <algorithm>
#include <limits>
#include <utility>

#include "engine/net/virtual_connection.h"
#include "engine/online/server_session.h"
#include "engine/state_buffer.h"

namespace pocket {
namespace {

constexpr uint8_t kWelcomeType = kSessionMessageBase;
constexpr uint8_t kRefusedType = kSessionMessageBase + 1;

// Where a refused client goes back to (the Room screen).
constexpr const char* kRoomScene = "res://scenes/room.scene";

const std::string kNoMember;

}  // namespace

// --- Session messages --------------------------------------------------------

bool send_session_welcome(Connection& conn, const SessionWelcome& welcome) {
    if (welcome.slot < 0 || welcome.slot > 255 || welcome.slot_count < 1 ||
        welcome.slot_count > 255 || welcome.tick_rate < 1 || welcome.tick_rate > 65535) {
        return false;
    }
    StateBuffer out;
    out.put(kWelcomeType);
    out.put(static_cast<uint8_t>(welcome.slot));
    out.put(static_cast<uint8_t>(welcome.slot_count));
    out.put(static_cast<uint16_t>(welcome.tick_rate));
    out.put(welcome.server_tick);
    return conn.send(out.as_string_view(), Delivery::Reliable);
}

bool send_session_refusal(Connection& conn) {
    StateBuffer out;
    out.put(kRefusedType);
    return conn.send(out.as_string_view(), Delivery::Reliable);
}

bool is_session_message(std::string_view raw) {
    return !raw.empty() && static_cast<uint8_t>(raw[0]) >= kSessionMessageBase;
}

SessionMessage read_session_message(std::string_view raw, SessionWelcome* welcome) {
    if (!is_session_message(raw)) return SessionMessage::None;
    StateBuffer in;
    in.assign_bytes(raw);
    uint8_t type = 0;
    in.get(type);
    if (type == kRefusedType) return in.ok() ? SessionMessage::Refused : SessionMessage::None;
    if (type != kWelcomeType) return SessionMessage::None;

    uint8_t slot = 0;
    uint8_t slot_count = 0;
    uint16_t tick_rate = 0;
    uint64_t server_tick = 0;
    in.get(slot);
    in.get(slot_count);
    in.get(tick_rate);
    in.get(server_tick);
    if (!in.ok() || slot_count == 0 || slot >= slot_count || tick_rate == 0) {
        return SessionMessage::None;
    }
    if (welcome) {
        welcome->slot = slot;
        welcome->slot_count = slot_count;
        welcome->tick_rate = tick_rate;
        welcome->server_tick = server_tick;
    }
    return SessionMessage::Welcome;
}

// --- SlotTable ---------------------------------------------------------------

void SlotTable::reset(int slot_count) {
    members_.assign(static_cast<size_t>(std::max(0, slot_count)), std::string());
    previous_.clear();
}

int SlotTable::get_occupied_count() const {
    return static_cast<int>(std::count_if(members_.begin(), members_.end(),
                                          [](const std::string& m) { return !m.empty(); }));
}

int SlotTable::admit(const std::string& member_id) {
    if (member_id.empty()) return -1;
    if (const int current = find_slot(member_id); current >= 0) return current;

    int slot = -1;
    for (const Previous& p : previous_) {
        if (p.member_id == member_id && members_[static_cast<size_t>(p.slot)].empty()) slot = p.slot;
    }
    for (size_t i = 0; slot < 0 && i < members_.size(); ++i) {
        if (members_[i].empty()) slot = static_cast<int>(i);
    }
    if (slot < 0) return -1;
    members_[static_cast<size_t>(slot)] = member_id;
    return slot;
}

void SlotTable::release_slot(int slot) {
    if (slot < 0 || slot >= get_slot_count()) return;
    std::string& member = members_[static_cast<size_t>(slot)];
    if (member.empty()) return;
    std::erase_if(previous_, [&](const Previous& p) { return p.member_id == member; });
    previous_.push_back({std::move(member), slot});
    member.clear();
}

int SlotTable::find_slot(const std::string& member_id) const {
    if (member_id.empty()) return -1;
    for (size_t i = 0; i < members_.size(); ++i) {
        if (members_[i] == member_id) return static_cast<int>(i);
    }
    return -1;
}

const std::string& SlotTable::get_member(int slot) const {
    if (slot < 0 || slot >= get_slot_count()) return kNoMember;
    return members_[static_cast<size_t>(slot)];
}

// --- ServerTickEstimate ------------------------------------------------------

void ServerTickEstimate::reset(uint64_t server_tick) {
    last_ = server_tick;
    since_ = 0;
}

void ServerTickEstimate::on_server_tick(uint64_t server_tick) { reset(server_tick); }

void ServerTickEstimate::advance() { since_ = std::min(since_ + 1, kMaxTicksAhead); }

// --- InputLead ---------------------------------------------------------------

void InputLead::begin_window() {
    worst_ = std::numeric_limits<int>::max();
    margins_.clear();
    reports_ = 0;
    late_reports_ = 0;
    late_wait_ = 0;
}

void InputLead::reset(uint64_t next_tick) {
    const Changes changes = changes_;
    const int last_change = last_change_;
    *this = InputLead(goal_);
    changes_ = changes;
    last_change_ = last_change;
    counts_from_ = next_tick;
    begin_window();
}

void InputLead::count_change(int ticks) {
    if (ticks < 0) changes_.held -= ticks;
    else changes_.caught_up += ticks;
    const int direction = ticks < 0 ? -1 : 1;
    if (last_change_ != 0 && direction != last_change_) ++changes_.reversals;
    last_change_ = direction;
}

void InputLead::on_arrival(uint64_t input_tick, int margin, int ticks, int late_ticks) {
    if (catch_up_ > 0 || input_tick < counts_from_) return;
    if (!is_strict()) {
        margins_.push_back(margin);
        return;
    }
    worst_ = std::min(worst_, margin);
    reports_ += ticks;
    if (margin < 0) late_reports_ += std::max(late_ticks, 1);
}

// The rarer late inputs should be, the longer it takes to judge them.
int InputLead::get_share_window() const {
    return static_cast<int>(std::clamp(kLateSamples / (1 - goal_.on_time), double{kWindow}, double{kMaxWindow}));
}

// The margin that the goal's share of the latest inputs had, or more.
int InputLead::get_margin_reached(size_t latest) const {
    std::vector<int> sorted(margins_.end() - static_cast<std::ptrdiff_t>(latest), margins_.end());
    const auto late = static_cast<std::ptrdiff_t>((1 - goal_.on_time) * static_cast<double>(latest));
    std::nth_element(sorted.begin(), sorted.begin() + late, sorted.end());
    return sorted[static_cast<size_t>(late)];
}

// Sets catch_up_ or ease_ if the goal's share of inputs is off its margin.
void InputLead::judge_share() {
    // Half of the latest far too late: the connection has slowed down.
    if (margins_.size() >= kRecent) {
        const auto far_late = std::count_if(margins_.end() - kRecent, margins_.end(),
                                            [this](int margin) { return margin < goal_.margin - kSlack; });
        if (far_late * 2 > kRecent) {
            catch_up_ = goal_.margin - get_margin_reached(kRecent);
            ease_ = 0;
            begin_window();
            return;
        }
    }
    if (ease_ > 0 || margins_.size() < static_cast<size_t>(get_share_window())) return;
    const int excess = get_margin_reached(margins_.size()) - goal_.margin;
    begin_window();
    if (excess < 0) {
        catch_up_ = -excess;
    } else if (excess > kSlack) {
        ease_ = excess;
        ease_gap_ = std::clamp(kWindow / ease_, 2, 12);
        ease_wait_ = ease_gap_;
    }
}

int InputLead::advance(uint64_t next_tick, Pace pace) {
    if (!is_strict() && catch_up_ == 0) judge_share();
    if (late_reports_ > 0) {
        ease_ = 0;
        const bool slower = pace != Pace::Moving || late_reports_ >= kLateReports;
        if (!slower && ++late_wait_ < kLateWait) return 1;
        catch_up_ = slower ? kTarget - worst_ : 1;
        window_ = std::min(window_ * 2, kMaxWindow);
        begin_window();
    }
    if (catch_up_ > 0) {
        const int extra = catch_up_ > kJump || pace != Pace::Moving ? catch_up_ : 1;
        catch_up_ -= extra;
        count_change(extra);
        // Judge the new lead only by inputs that have all of it: from the
        // last one of the step that completes it.
        if (catch_up_ == 0) counts_from_ = next_tick + static_cast<uint64_t>(extra);
        return 1 + extra;
    }
    if (pace == Pace::Fixed) return 1;
    if (ease_ > 0) {
        if (pace == Pace::Moving && --ease_wait_ > 0) return 1;
        ease_wait_ = ease_gap_;
        count_change(-1);
        if (--ease_ == 0) {
            counts_from_ = next_tick;
            begin_window();
        }
        return 0;
    }
    if (reports_ >= (pace == Pace::Still ? kStillWindow : window_)) {
        if (worst_ > kTarget + (pace == Pace::Still ? 0 : kSlack)) {
            ease_ = worst_ - kTarget;
            ease_gap_ = std::clamp(kWindow / ease_, 2, 12);
            ease_wait_ = ease_gap_;
        } else {
            window_ = std::max(window_ / 2, kWindow);
        }
        begin_window();
    }
    return 1;
}

// --- ReadyGate ---------------------------------------------------------------

void ReadyGate::begin(const std::vector<int>& slots, uint64_t deadline_tick) {
    entries_.clear();
    for (int slot : slots) {
        if (std::none_of(entries_.begin(), entries_.end(), [slot](const Entry& e) { return e.slot == slot; })) {
            entries_.push_back({slot, false});
        }
    }
    deadline_tick_ = deadline_tick;
}

void ReadyGate::mark_ready(int slot) {
    for (Entry& e : entries_) {
        if (e.slot == slot) e.ready = true;
    }
}

void ReadyGate::drop_slot(int slot) {
    std::erase_if(entries_, [slot](const Entry& e) { return e.slot == slot; });
}

bool ReadyGate::is_ready(int slot) const {
    return std::any_of(entries_.begin(), entries_.end(),
                       [slot](const Entry& e) { return e.slot == slot && e.ready; });
}

bool ReadyGate::is_settled(uint64_t tick) const {
    if (tick >= deadline_tick_) return true;
    return std::all_of(entries_.begin(), entries_.end(), [](const Entry& e) { return e.ready; });
}

std::vector<int> ReadyGate::get_waiting_slots() const {
    std::vector<int> out;
    for (const Entry& e : entries_) {
        if (!e.ready) out.push_back(e.slot);
    }
    return out;
}

// --- MatchHost ---------------------------------------------------------------

MatchHost::MatchHost(std::unique_ptr<MatchServer> server, int slot_count)
    : server_(std::move(server)), slots_(slot_count) {}

int MatchHost::admit(const std::string& member_id, std::unique_ptr<Connection> conn) {
    if (!conn) return -1;
    const int slot = slots_.admit(member_id);
    if (slot < 0) {
        send_session_refusal(*conn);
        return -1;  // dropping conn closes this member's game channel
    }
    server_->set_member(slot, member_id);
    if (!server_->add_client(slot, std::move(conn))) {
        slots_.release_slot(slot);
        return -1;
    }
    return slot;
}

void MatchHost::step_tick() {
    server_->step_tick();
    for (int slot = 0; slot < slots_.get_slot_count(); ++slot) {
        if (!slots_.get_member(slot).empty() && !server_->is_client_connected(slot)) {
            slots_.release_slot(slot);
        }
    }
}

// --- MultiplayerSession ------------------------------------------------------

MultiplayerSession::MultiplayerSession(std::string name, std::string scene_path, int slot_count)
    : Node(std::move(name)), scene_path_(std::move(scene_path)), slot_count_(slot_count) {
    process_mode = ProcessMode::Always;
}

void MultiplayerSession::enter_match(SceneTree& tree) {
    leave_match(tree);

    ServerSession* room = tree.server_session;
    if (!room) return;

    if (room->get_mode() == ServerSession::Mode::Hosting) {
        const auto& members = room->get_members();
        if (members.size() < 2) return;  // a host alone plays solo
        room->set_host_scene(scene_path_);

        auto server = create_server(tree, slot_count_);
        if (!server) return;
        host_ = std::make_unique<MatchHost>(std::move(server), slot_count_);

        std::string host_id = "host";
        for (const RoomMember& m : members) {
            if (m.is_host && !m.player_id.empty()) host_id = m.player_id;
        }
        ConnectionPair local = create_virtual_connection_pair();
        host_->admit(host_id, std::move(local.a));
        for (const RoomMember& m : members) {
            if (m.is_host) continue;
            if (auto conn = room->open_peer_game_connection(m.player_id)) host_->admit(m.player_id, std::move(conn));
        }

        client_ = create_client(std::move(local.b));
        tree.tick_driver = this;
        on_match_entered(tree);
        return;
    }

    if (room->get_mode() == ServerSession::Mode::Joined && room->get_active_room_scene() == scene_path_) {
        auto conn = room->open_host_game_connection();
        if (!conn) return;
        client_ = create_client(std::move(conn));
        tree.tick_driver = this;
        on_match_entered(tree);
    }
}

void MultiplayerSession::return_to_room(SceneTree& tree) {
    if (returning_to_room_) return;
    returning_to_room_ = true;
    ServerSession* room = tree.server_session;
    if (room && room->release_scene_changes()) return;
    tree.change_scene_to_file(room && room->is_in_room() ? kRoomScene : "res://scenes/servers.scene");
}

void MultiplayerSession::leave_match(SceneTree& tree) {
    if (tree.tick_driver == this) tree.tick_driver = nullptr;
    const bool was_active = client_ || host_;
    client_.reset();
    host_.reset();
    returning_to_room_ = false;
    if (was_active) on_match_left(tree);
}

void MultiplayerSession::advance_input_tick(SceneTree& tree) {
    if (tree.server_session) tree.server_session->pump_connections();
    // Free the slots of members who left before admitting new requests, so
    // someone who leaves and comes straight back finds their slot free.
    if (host_) host_->step_tick();
    if (host_ && tree.server_session) {
        for (const std::string& pid : tree.server_session->take_join_match_requests()) {
            if (auto conn = tree.server_session->open_peer_game_connection(pid)) host_->admit(pid, std::move(conn));
        }
    }
    if (client_) {
        client_->advance_tick(tree);
        if (client_->is_refused() && !returning_to_room_) {
            returning_to_room_ = true;
            tree.change_scene_to_file(kRoomScene);
        }
    }
}

}  // namespace pocket

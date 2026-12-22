#include "afterparty.h"

#include <algorithm>

#include "engine/scene_file.h"
#include "engine/scene_tree.h"
#include "game/scenes.h"

namespace pocket {
void register_afterparty_types(NodeRegistry& registry) {
    registry.add<afterparty::Afterparty>("Afterparty");
}
}  // namespace pocket

namespace pocket::afterparty {

Afterparty::Afterparty() : Node2D("Afterparty") {
    events_ = add_child<Events>();
    for (int i = 0; i < 2; ++i) {
        scores_[i] = add_child<Score>();
        scores_[i]->set_name(i ? "Comets" : "Kites");
        scores_[i]->team = i;
    }
}

bool Afterparty::_set(std::string_view key, const Value& v) {
    if (key == "case_position") return v.get(&stage_.road_case);
    if (key == "lead_spawn") return v.get(&stage_.spawns[0]);
    if (key == "fan_spawn") return v.get(&stage_.spawns[1]);
    if (key == "baton_spawn") return v.get(&stage_.spawns[2]);
    if (key == "run_speed") return v.get(&stage_.speed) && stage_.speed > 0 && stage_.speed <= 360;
    if (key == "winning_tags") return v.get(&stage_.goal) && stage_.goal >= 1 && stage_.goal <= 9;
    return Node2D::_set(key, v);
}

void Afterparty::_ready() {
    get_tree()->audio().play_music("res://assets/music/afterparty/spotlight.wav", .42f);
}

void Afterparty::_exit_tree() {
    get_tree()->audio().stop_music();
}

void Afterparty::begin_rally() {
    round_.reset(stage_, points(0) + points(1));
    phase_ = Phase::Rally;
}

void Afterparty::select(const Input& input) {
    Profile& p = profiles_[0];
    auto& audio = get_tree()->audio();
    if (input.is_action_just_pressed("interact")) {
        phase_ = Phase::Role;
        p = {-1,-1,-1,-1};
        cursor_ = 2;
        return;
    }
    const int count = phase_ == Phase::Versus ? 1 : 6;
    const int dx = input.is_action_just_pressed("move_right") - input.is_action_just_pressed("move_left");
    const int dy = input.is_action_just_pressed("move_down") - input.is_action_just_pressed("move_up");
    cursor_ = (cursor_ + dx + 2 * dy + count) % count;
    if (!input.is_action_just_pressed("ui_accept")) return;
    audio.play("res://assets/sfx/afterparty/select.wav", .15f);
    if (phase_ == Phase::Role) {
        p.role = cursor_;
        cursor_ = 1;
        phase_ = Phase::Traits;
    } else if (phase_ == Phase::Traits) {
        if (p.first == cursor_) {
            p.first = -1;
        } else if (p.first < 0) {
            p.first = cursor_;
            cursor_ = (cursor_ + 1) % 6;
        } else {
            p.second = cursor_;
            cursor_ = 2;
            phase_ = Phase::Habit;
        }
    } else if (phase_ == Phase::Habit) {
        p.habit = cursor_;
        phase_ = Phase::Versus;
        audio.play("res://assets/sfx/afterparty/rise.wav", .09f);
    } else {
        audio.play_music("res://assets/music/afterparty/rally.wav", .38f);
        audio.play("res://assets/sfx/afterparty/crash.wav", .06f);
        begin_rally();
    }
}

void Afterparty::play(const Input& input, double delta) {
    const auto dt = static_cast<real_t>(delta);
    const Vec2 movement{input.get_axis("move_left","move_right"),input.get_axis("move_up","move_down")};
    round_.move(stage_, movement, dt);
    Audio& audio = get_tree()->audio();
    // Sample everyone's intent after all six moves. Fire and hit eligibility are
    // identical for humans and bots. The nearest visible opponent is aim assist.
    for (int i = 0; i < 6; ++i) {
        auto& member = round_.cast[i];
        const int target = round_.target(i, stage_);
        Vec2 aim = target < 0 ? member.aim : round_.cast[target].feet - member.feet;
        if (i == 0) {
            if (!input.is_action_pressed("fire")) continue;
        } else if (target < 0 || aim.length() > member.reach()) {
            continue;
        }
        if (!round_.fire(i, aim, *events_, get_tree()->get_physics_tick())) continue;
        audio.play(i % 2 ? "res://assets/sfx/afterparty/pop-b.wav" : "res://assets/sfx/afterparty/pop-a.wav",
                   i == 0 ? .52f : .27f);
    }
    const Contacts result = round_.advance(stage_, dt);
    if (result.player_missed) audio.play("res://assets/sfx/afterparty/miss.wav", .18f);
    if (!result.tag.attacker_id) return;
    record_tag(result.tag);
    impact_at_ = clock_;
    phase_ = Phase::Impact;
    audio.play("res://assets/sfx/afterparty/impact.wav", .28f);
    if (points(result.tag.attacker_team) == stage_.goal) {
        audio.stop_music();
        audio.play("res://assets/music/afterparty/win.wav", .45f);
    } else if (points(0) == points(1)) {
        audio.play("res://assets/music/afterparty/tie.wav", .30f);
    }
}

void Afterparty::record_tag(const UnitDestroyed& hit) {
    const auto repeats = std::count_if(history_.begin(), history_.end(), [&](const TagEntry& entry) {
        return entry.hit.attacker_id == hit.attacker_id && entry.hit.victim_id == hit.victim_id;
    });
    auto line = headline(profiles_[hit.attacker_id - 1], profiles_[hit.victim_id - 1]);
    if (repeats == 1) line = "THE REMIX HIT, TOO.";
    if (repeats >= 2) line = "STUCK ON REPEAT.";
    events_->unit_destroyed.emit(hit);
    // Both Score nodes have applied this point. Keep the score as it stood then.
    history_.push_back({hit, line, points(0), points(1)});
}

void Afterparty::browse_history(const Input& input) {
    wheel_remainder_ += input.get_scroll();
    const int wheel = static_cast<int>(wheel_remainder_);
    wheel_remainder_ -= wheel;
    const int step = input.is_action_just_pressed("move_down") - input.is_action_just_pressed("move_up");
    const int limit = std::max(0, static_cast<int>(history_.size()) - visible_tags);
    history_offset_ = std::clamp(history_offset_ + step + wheel, 0, limit);
}

void Afterparty::_physics_process(double delta) {
    const Input& input = get_tree()->input();
    const double previous = clock_;
    clock_ += delta;
    if (phase_ == Phase::Rally) {
        play(input, delta);
    } else if (phase_ == Phase::Impact) {
        // Finish the six-frame burst, not a reading timer. The HUD survives the reset.
        if (clock_ - impact_at_ < burst_frames / burst_fps) return;
        if (points(history_.back().hit.attacker_team) >= stage_.goal) phase_ = Phase::Result;
        else begin_rally();
    } else if (phase_ == Phase::Result) {
        if (input.is_action_just_pressed("interact")) {
            get_tree()->reload_current_scene();
        } else if (input.is_action_just_pressed("ui_accept")) {
            scores_[0]->score = scores_[1]->score = 0;
            history_.clear();
            history_offset_ = 0;
            wheel_remainder_ = 0;
            get_tree()->audio().play_music("res://assets/music/afterparty/rally.wav", .38f);
            begin_rally();
        } else {
            browse_history(input);
            // Let the winning flourish finish even though results now appear immediately.
            const double encore = impact_at_ + 2.05;
            if (previous < encore && clock_ >= encore)
                get_tree()->audio().play("res://assets/music/afterparty/encore.wav", .24f);
        }
    } else {
        select(input);
    }
}

}  // namespace pocket::afterparty

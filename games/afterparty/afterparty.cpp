#include "afterparty.h"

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
    tag_ = {};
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
    tag_ = result.tag;
    ++tags_[tag_.attacker_id - 1];
    events_->unit_destroyed.emit(tag_);  // Both Score nodes observe the same hit as the feed.
    clock_ = 0;
    phase_ = Phase::Feed;
    audio.play("res://assets/sfx/afterparty/impact.wav", .28f);
    if (points(tag_.attacker_team) == stage_.goal) {
        audio.stop_music();
        audio.play("res://assets/music/afterparty/win.wav", .45f);
    } else if (points(0) == points(1)) {
        audio.play("res://assets/music/afterparty/tie.wav", .30f);
    }
}

void Afterparty::_physics_process(double delta) {
    const Input& input = get_tree()->input();
    clock_ += delta;
    if (phase_ == Phase::Rally) {
        play(input, delta);
    } else if (phase_ == Phase::Feed) {
        if (clock_ < 2.65) return;
        if (points(tag_.attacker_team) >= stage_.goal) {
            phase_ = Phase::Result;
            get_tree()->audio().play("res://assets/music/afterparty/encore.wav", .24f);
        } else {
            begin_rally();
        }
    } else if (phase_ == Phase::Result) {
        if (input.is_action_just_pressed("interact")) {
            get_tree()->reload_current_scene();
        } else if (input.is_action_just_pressed("ui_accept")) {
            scores_[0]->score = scores_[1]->score = 0;
            tags_.fill(0);
            get_tree()->audio().play_music("res://assets/music/afterparty/rally.wav", .38f);
            begin_rally();
        }
    } else {
        select(input);
    }
}

}  // namespace pocket::afterparty

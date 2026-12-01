#include "game/common.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "engine/scene_tree.h"
#include "engine/scene_file.h"
#include "engine/value.h"

namespace pocket {

void Level::_enter_tree() {
    if (has_gravity_) get_tree()->physics_space().default_gravity = gravity_;
}

bool Level::_set(std::string_view key, const Value& value) {
    if (key == "gravity") return has_gravity_ = value.get(&gravity_);
    return Node::_set(key, value);
}

void Match::end(Phase result) {
    if (!is_playing()) return;
    phase = result;
    ended_time_ = 0;
    announce(result == Phase::Won ? win_text_ : lose_text_, -1);
}

void Match::announce(std::string text, double seconds) {
    banner_ = std::move(text);
    banner_time_ = seconds;
}

void Match::_physics_process(double delta) {
    if (banner_time_ > 0) {
        banner_time_ -= delta;
        if (banner_time_ <= 0) banner_.clear();
    }
    const Input& input = get_tree()->input();
    bool pointer_down = input.pointer().down;
    bool tapped = pointer_down && !pointer_was_down_;
    pointer_was_down_ = pointer_down;
    if (is_playing()) return;
    ended_time_ += delta;
    // A moment's pause first, so a held key or a last shot doesn't skip it.
    if (ended_time_ > 1.0 && (input.is_action_just_pressed("restart") || tapped)) {
        get_tree()->reload_current_scene();
    }
}

bool Match::_set(std::string_view key, const Value& value) {
    if (key == "win_text") return value.get(&win_text_);
    if (key == "lose_text") return value.get(&lose_text_);
    return Node::_set(key, value);
}

void Lives::lose_life() {
    Match* match = find_match(get_tree());
    if (match && !match->is_playing()) return;
    if (lives > 1) {
        --lives;
        return;
    }
    lives = 0;
    if (match) match->lose();
}

bool Lives::_set(std::string_view key, const Value& value) {
    if (key == "lives") return value.get(&lives);
    return Node::_set(key, value);
}

namespace {
Node* first_in_group(SceneTree* tree, const char* group) {
    if (!tree) return nullptr;
    auto nodes = tree->get_nodes_in_group(group);
    return nodes.empty() ? nullptr : nodes.front();
}
}  // namespace

Match* find_match(SceneTree* tree) { return static_cast<Match*>(first_in_group(tree, "match")); }
Score* find_score(SceneTree* tree) { return static_cast<Score*>(first_in_group(tree, "score")); }
Lives* find_lives(SceneTree* tree) { return static_cast<Lives*>(first_in_group(tree, "lives")); }
PlayerHealth* find_player_health(SceneTree* tree) {
    return static_cast<PlayerHealth*>(first_in_group(tree, "player_health"));
}
Waves* find_waves(SceneTree* tree) { return static_cast<Waves*>(first_in_group(tree, "waves")); }

bool match_playing(SceneTree* tree) {
    const Match* match = find_match(tree);
    return !match || match->is_playing();
}

void add_score(SceneTree* tree, int points) {
    if (Score* score = find_score(tree)) score->add(points);
}

Block::Block() : StaticBody2D("Block") {
    collision_layer = kLayerWorld;
    collision_mask = 0;  // static: looks for nothing
    shape_ = add_child<CollisionShape2D>(Shape2D::rectangle(size_));
}

bool Block::_set(std::string_view key, const Value& value) {
    if (key == "size") {
        if (!value.get(&size_)) return false;
        shape_->shape = Shape2D::rectangle(size_);
        return true;
    }
    if (key == "color") return value.get(&color_);
    if (key == "one_way") {
        if (!value.get(&one_way_)) return false;
        shape_->one_way_collision = one_way_;
        return true;
    }
    return StaticBody2D::_set(key, value);
}

void Block::_draw(Canvas& canvas) {
    Vec2 half = size_ / 2;
    canvas.fill_rect(-half, size_, color_);
    // A lighter top edge, and a darker one along one-way planks' undersides.
    Color top{static_cast<uint8_t>(std::min(255, color_.r + 40)),
              static_cast<uint8_t>(std::min(255, color_.g + 40)),
              static_cast<uint8_t>(std::min(255, color_.b + 40)), 255};
    canvas.fill_rect(-half, {size_.x, 2}, top);
    if (one_way_) canvas.fill_rect({-half.x, half.y - 2}, {size_.x, 2}, Color{20, 24, 34, 255});
}

Pickup::Pickup() : Area2D("Pickup") {
    collision_layer = kLayerPickup;
    collision_mask = kLayerPlayer;
    add_child<CollisionShape2D>(Shape2D::circle(10));
}

bool Pickup::_set(std::string_view key, const Value& value) {
    if (key == "value") return value.get(&value_);
    return Area2D::_set(key, value);
}

void Pickup::_ready() {
    body_entered.connect([this](Node2D* body) {
        if (!body->is_in_group("players") || is_queued_for_deletion()) return;
        add_score(get_tree(), value_);
        collected.emit(value_);
        queue_free();
    });
}

void Pickup::_process(double delta) { time_ += delta; }

void Pickup::_draw(Canvas& canvas) {
    // Bob gently; drawing only, the collision shape stays put.
    real_t bob = static_cast<real_t>(std::sin(time_ * 4.0)) * 3;
    canvas.fill_circle({0, bob}, 9, Color{240, 170, 50, 255});
    canvas.fill_circle({-3, bob - 3}, 3, Color{255, 230, 150, 255});
}

namespace {
void set_action(Input& input, const char* action, bool& held, bool want) {
    if (want != held) {
        input.set_action_strength(action, want ? 1 : 0);
        held = want;
    }
}
}  // namespace

void TouchControls::_physics_process(double delta) {
    (void)delta;
    Input& input = get_tree()->input();
    const PointerState& p = input.pointer();
    Vec2 screen = get_tree()->viewport_size;
    bool touching = p.kind == PointerKind::Touch && p.down;
    bool in_jump_zone = touching && p.position.y < screen.y / 3;
    set_action(input, "jump", jump_, in_jump_zone);
    set_action(input, "move_left", left_, touching && !in_jump_zone && p.position.x < screen.x / 2);
    set_action(input, "move_right", right_,
               touching && !in_jump_zone && p.position.x >= screen.x / 2);
}

void TouchControls::_draw(Canvas& canvas) {
    // Only shown while touching.
    if (!jump_ && !left_ && !right_) return;
    Vec2 screen = get_tree()->viewport_size;
    real_t zone = screen.y / 3;
    Color active{255, 255, 255, 40};
    if (jump_) canvas.fill_rect({0, 0}, {screen.x, zone}, active);
    if (left_) canvas.fill_rect({0, zone}, {screen.x / 2, screen.y - zone}, active);
    if (right_) canvas.fill_rect({screen.x / 2, zone}, {screen.x / 2, screen.y - zone}, active);
}

bool Hud::_set(std::string_view key, const Value& value) {
    if (key == "hint") return value.get(&hint_);
    return Node::_set(key, value);
}

void Hud::_draw(Canvas& canvas) {
    SceneTree* tree = get_tree();
    const Match* match = find_match(tree);
    const Score* score = find_score(tree);
    const Lives* lives = find_lives(tree);
    const PlayerHealth* health = find_player_health(tree);
    const Waves* waves = find_waves(tree);
    int points = score ? score->score : 0;
    char line[64];
    std::snprintf(line, sizeof line, "SCORE %04d  LIVES %d", points, lives ? lives->lives : 0);
    Vec2 screen = tree->viewport_size;
    real_t width = screen.x;
    auto centred = [&](std::string_view text, real_t y, int scale, Color color) {
        real_t w = 8 * static_cast<real_t>(scale) * static_cast<real_t>(text.size());
        canvas.draw_text({(width - w) / 2, y}, text, color, scale);
    };
    if (match && !match->banner().empty()) {
        canvas.fill_rect({0, screen.y / 2 - 44}, {width, 88}, Color{10, 12, 20, 170});
        bool ended = !match->is_playing();
        centred(match->banner(), screen.y / 2 - (ended ? 36 : 16), 4, Color{255, 230, 150, 255});
        if (ended) {
            char total[32];
            std::snprintf(total, sizeof total, "SCORE %d", points);
            centred(total, screen.y / 2 + 2, 2, Color{220, 230, 240, 255});
            centred("R OR TAP TO PLAY AGAIN", screen.y / 2 + 22, 2, Color{150, 160, 180, 255});
        }
    }
    if (waves && waves->wave_count() > 0) {
        char wave[32];
        std::snprintf(wave, sizeof wave, "WAVE %d/%d", waves->wave, waves->wave_count());
        canvas.draw_text({500, 4}, wave, Color{180, 190, 210, 255}, 2);
    }
    canvas.fill_rect({0, 0}, {width, 24}, Color{10, 12, 20, 160});
    canvas.draw_text({8, 4}, line, Color{255, 230, 150, 255}, 2);
    if (health && health->max_health > 0) {
        // Health bar after the score and lives.
        real_t fraction = std::clamp(static_cast<real_t>(health->health) / static_cast<real_t>(health->max_health),
                                     0.0f, 1.0f);
        Color fill = fraction > 0.35f ? Color{120, 220, 140, 255} : Color{255, 91, 74, 255};
        canvas.fill_rect({340, 7}, {140, 10}, Color{40, 44, 56, 255});
        canvas.fill_rect({340, 7}, {140 * fraction, 10}, fill);
    }
    canvas.draw_text({width - 8 - 8 * static_cast<real_t>(hint_.size()), 8}, hint_,
                     Color{130, 140, 160, 255});
}

// --- Waves ---------------------------------------------------------------

namespace {

// Blinks where a unit is about to arrive, then brings it in.
class SpawnMarker : public Node2D {
public:
    SpawnMarker(Vec2 at, std::string scene, real_t heading_degrees)
        : Node2D("SpawnMarker"), scene_(std::move(scene)), heading_degrees_(heading_degrees) {
        position = at;
        add_to_group("enemies");  // the wave isn't clear while one is coming
    }

    static constexpr double kWarning = 0.9;

protected:
    void _physics_process(double delta) override {
        age_ += delta;
        if (age_ < kWarning || is_queued_for_deletion()) return;
        SceneError error;
        std::unique_ptr<Node> unit = get_tree()->instantiate(scene_, &error);
        if (!unit) {
            std::fprintf(stderr, "%s\n", error.to_string().c_str());
        } else {
            unit->set("position", Value::of(position));
            unit->set("heading_degrees", Value::of(heading_degrees_));
            get_parent()->add_child(std::move(unit));
        }
        queue_free();
    }

    void _draw(Canvas& canvas) override {
        bool on = static_cast<int>(age_ * 8) % 2 == 0;
        real_t r = 10 + 14 * static_cast<real_t>(age_ / kWarning);
        canvas.stroke_circle({}, r, Color{255, 120, 80, static_cast<uint8_t>(on ? 230 : 90)});
        canvas.stroke_circle({}, r * 0.6f, Color{255, 200, 120, static_cast<uint8_t>(on ? 160 : 60)});
    }

private:
    std::string scene_;
    real_t heading_degrees_;
    double age_ = 0;
};

}  // namespace

bool Spawn::_set(std::string_view key, const Value& value) {
    if (key == "scene") return value.get(&scene);
    if (key == "delay") return value.get(&delay);
    if (key == "heading_degrees") return value.get(&heading_degrees);
    return Node2D::_set(key, value);
}

bool Waves::_set(std::string_view key, const Value& value) {
    if (key == "first_delay") return value.get(&first_delay_);
    if (key == "gap") return value.get(&gap_);
    return Node::_set(key, value);
}

void Waves::_ready() {
    for (int i = 0; i < get_child_count(); ++i) {
        if (get_child(i)->is_in_group("wave")) waves_.push_back(get_child(i));
    }
    timer_ = first_delay_;
}

void Waves::start_wave(int index) {
    current_ = index;
    wave_time_ = 0;
    spawning_ = true;
    wave = index + 1;
    if (Match* match = find_match(get_tree())) {
        char text[32];
        std::snprintf(text, sizeof text, "WAVE %d", index + 1);
        match->announce(text, 1.5);
    }
}

void Waves::_physics_process(double delta) {
    Match* match = find_match(get_tree());
    if (match && !match->is_playing()) return;
    if (spawning_) {
        // Bring in this wave's units as their delays come up.
        double before = wave_time_;
        wave_time_ += delta;
        bool more = false;
        Node* this_wave = waves_[static_cast<size_t>(current_)];
        for (int i = 0; i < this_wave->get_child_count(); ++i) {
            Node* child = this_wave->get_child(i);
            if (!child->is_in_group("spawn")) continue;
            auto* spawn = static_cast<Spawn*>(child);
            if (spawn->delay >= before && spawn->delay < wave_time_) {
                get_parent()->add_child<SpawnMarker>(spawn->position, spawn->scene, spawn->heading_degrees);
            }
            if (spawn->delay >= wave_time_) more = true;
        }
        spawning_ = more;
        return;
    }
    // Between waves: wait for the field to clear, then the gap.
    if (!get_tree()->get_nodes_in_group("enemies").empty()) {
        timer_ = current_ < 0 ? timer_ : gap_;
        if (current_ >= 0) return;
    }
    timer_ -= delta;
    if (timer_ > 0) return;
    if (current_ + 1 < static_cast<int>(waves_.size())) {
        start_wave(current_ + 1);
    } else if (match && current_ >= 0) {
        match->win();
    }
}

void DebugToggles::_physics_process(double delta) {
    (void)delta;
    SceneTree* tree = get_tree();
    if (tree->input().is_action_just_pressed("debug_collisions")) {
        tree->debug_collisions = !tree->debug_collisions;
    }
}

}  // namespace pocket

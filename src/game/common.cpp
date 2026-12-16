#include "game/common.h"
#include "game/scenes.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

#include "engine/input_prompts.h"
#include "engine/online/game_services.h"
#include "engine/online/online_account.h"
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

void Match::_ready() {
    if (!music_.empty()) {
        get_tree()->audio().play_music(music_, music_gain_, true);
    }
}

void Match::_exit_tree() {
    if ((!music_.empty() || !win_music_.empty()) && get_tree()) {
        get_tree()->audio().stop_music();
    }
}

void Match::end(Phase result) {
    if (!is_playing()) return;
    phase = result;
    ended_time_ = 0;
    announce(result == Phase::Won ? win_text_ : lose_text_, -1);
    if (result == Phase::Won && !win_music_.empty()) {
        get_tree()->audio().play_music(win_music_, win_music_gain_, false);
    } else if (!music_.empty()) {
        get_tree()->audio().stop_music();
    }
}

void Match::reset() {
    phase = Phase::Playing;
    banner_.clear();
    banner_time_ = 0;
    ended_time_ = 0;
    if (!music_.empty()) {
        get_tree()->audio().play_music(music_, music_gain_, true);
    } else if (!win_music_.empty()) {
        get_tree()->audio().stop_music();
    }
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
    if (auto_reload && ended_time_ > 1.0 && !get_tree()->is_predicting() &&
        (input.is_action_just_pressed("restart") || tapped)) {
        get_tree()->reload_current_scene();
    }
}

void Match::_save_state(StateBuffer& out) const {
    out.put(phase);
    out.put_string(banner_);
    out.put(banner_time_);
    out.put(ended_time_);
    out.put(pointer_was_down_);
}

void Match::_load_state(StateBuffer& in) {
    in.get(phase);
    in.get_string(banner_);
    in.get(banner_time_);
    in.get(ended_time_);
    in.get(pointer_was_down_);
}

bool Match::_set(std::string_view key, const Value& value) {
    if (key == "win_text") return value.get(&win_text_);
    if (key == "lose_text") return value.get(&lose_text_);
    if (key == "auto_reload") return value.get(&auto_reload);
    if (key == "music") return value.get(&music_);
    if (key == "music_gain") {
        real_t g = 0;
        if (!value.get(&g) || !std::isfinite(g) || g <= 0.0f) return false;
        music_gain_ = g;
        return true;
    }
    if (key == "win_music") return value.get(&win_music_);
    if (key == "win_music_gain") {
        real_t g = 0;
        if (!value.get(&g) || !std::isfinite(g) || g <= 0.0f) return false;
        win_music_gain_ = g;
        return true;
    }
    return Node::_set(key, value);
}

uint32_t team_layer(int team) {
    switch (team) {
    case 0: return kLayerPlayer;
    case 1: return kLayerEnemy;
    case 2: return 1u << 4;
    case 3: return 1u << 5;
    default: return 0;
    }
}

uint32_t opponent_layers(int team) {
    uint32_t layers = 0;
    for (int t = 0; t < kMaxTeams; ++t) {
        if (t != team) layers |= team_layer(t);
    }
    return layers;
}

void Score::_ready() {
    if (Events* events = find_events(get_tree())) {
        connection_ = events->unit_destroyed.connect([this](const UnitDestroyed& e) {
            if (e.attacker_team == team) score += e.points;
        });
    }
}

void Score::_exit_tree() {
    if (Events* events = find_events(get_tree()); events && connection_) events->unit_destroyed.disconnect(connection_);
    connection_ = 0;
}

bool Score::_set(std::string_view key, const Value& value) {
    if (key == "team") return value.get(&team) && team >= 0 && team < kMaxTeams;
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

Events* find_events(SceneTree* tree) { return static_cast<Events*>(first_in_group(tree, "events")); }
Match* find_match(SceneTree* tree) { return static_cast<Match*>(first_in_group(tree, "match")); }
Score* find_score(SceneTree* tree) { return static_cast<Score*>(first_in_group(tree, "score")); }
Lives* find_lives(SceneTree* tree) { return static_cast<Lives*>(first_in_group(tree, "lives")); }
PlayerHealth* find_player_health(SceneTree* tree) {
    return static_cast<PlayerHealth*>(first_in_group(tree, "player_health"));
}
std::vector<const HudStatus*> find_hud_status(SceneTree* tree) {
    std::vector<const HudStatus*> out;
    if (!tree) return out;
    for (Node* n : tree->get_nodes_in_group("hud_status")) out.push_back(static_cast<const HudStatus*>(n));
    return out;
}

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

void Block::_ready() {
    Node* s = get_node("Sprite");
    sprite_ = (s && s->as_sprite2d()) ? s : nullptr;
}

void Block::_draw(Canvas& canvas) {
    if (sprite_) return;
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
    add_to_group("town_items");
    collision_layer = kLayerPickup;
    collision_mask = kLayerPlayer;
    add_child<CollisionShape2D>(Shape2D::circle(10));
}

bool Pickup::_set(std::string_view key, const Value& value) {
    if (key == "value") return value.get(&value_);
    if (key == "wins_match") return value.get(&wins_match_);
    return Area2D::_set(key, value);
}

void Pickup::_ready() {
    body_entered.connect([this](Node2D* body) {
        SceneTree* tree = get_tree();
        if (is_in_group("server_confirmed")) return;
        if (!body->is_in_group("players") || is_queued_for_deletion() || collected_ || !match_playing(tree)) return;
        add_score(tree, value_);
        if (tree->allows(Feedback::Responsive)) tree->audio().play("res://assets/sfx/item-get.wav", 0.55f);
        if (tree->is_predicting()) {
            collected_ = true;  // stays until the collection is agreed
            return;
        }
        collected.emit(value_);
        if (wins_match_) {
            if (Match* match = find_match(tree)) match->win();
        }
        queue_free();
    });
}

void Pickup::_process(double delta) { time_ += delta; }

void Pickup::_draw(Canvas& canvas) {
    // Bob gently; drawing only, the collision shape stays put.
    real_t bob = static_cast<real_t>(std::sin(time_ * 4.0)) * 3;
    if (wins_match_) {
        canvas.stroke_circle({0, bob}, 15, Color{255, 240, 170, 220});
        canvas.fill_circle({0, bob}, 11, Color{240, 170, 50, 255});
        canvas.fill_circle({-3, bob - 3}, 4, Color{255, 230, 150, 255});
    } else {
        canvas.fill_circle({0, bob}, 9, Color{240, 170, 50, 255});
        canvas.fill_circle({-3, bob - 3}, 3, Color{255, 230, 150, 255});
    }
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
    if (key == "hint_action") return value.get(&hint_action_);
    return Node::_set(key, value);
}

void Hud::_draw(Canvas& canvas) {
    SceneTree* tree = get_tree();
    const InputDevice device = tree->input().active_device();
    const Match* match = find_match(tree);
    const Score* score = find_score(tree);
    const Lives* lives = find_lives(tree);
    const PlayerHealth* health = find_player_health(tree);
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
            if (match->auto_reload) {
                const PromptGlyph restart = prompt_for_action("restart", device);
                const std::string_view prefix =
                    (device == InputDevice::Touch || device == InputDevice::Pen) ? "" : "PRESS ";
                draw_prompt_line_centered(canvas, width, screen.y / 2 + 22, prefix, restart,
                                          " TO PLAY AGAIN", 2, Color{150, 160, 180, 255},
                                          Color{255, 230, 150, 255});
            }
        }
    }
    canvas.fill_rect({0, 0}, {width, 24}, Color{10, 12, 20, 160});
    // The game's own status (Town Sweep: the wave on the top bar, plus any
    // extra active readouts like a powerup timer stacked below it).
    int status_index = 0;
    for (const HudStatus* status : find_hud_status(tree)) {
        std::string text = status->hud_text();
        if (text.empty()) continue;
        if (status_index == 0) {
            canvas.draw_text({500, 4}, text, Color{180, 190, 210, 255}, 2);
        } else {
            real_t y = 28 + static_cast<real_t>(status_index - 1) * 24;
            real_t pill_w = 16 + 16 * static_cast<real_t>(text.size());
            canvas.fill_rect({8, y}, {pill_w, 22}, Color{10, 12, 20, 175});
            canvas.draw_text({16, y + 3}, text, Color{120, 235, 255, 255}, 2);
        }
        ++status_index;
    }
    canvas.draw_text({8, 4}, line, Color{255, 230, 150, 255}, 2);
    if (health && health->max_health > 0) {
        // Health bar after the score and lives.
        real_t fraction = std::clamp(static_cast<real_t>(health->health) / static_cast<real_t>(health->max_health),
                                     0.0f, 1.0f);
        Color fill = fraction > 0.35f ? Color{120, 220, 140, 255} : Color{255, 91, 74, 255};
        canvas.fill_rect({340, 7}, {140, 10}, Color{40, 44, 56, 255});
        canvas.fill_rect({340, 7}, {140 * fraction, 10}, fill);
    }
    if (!hint_action_.empty()) {
        const PromptGlyph glyph = prompt_for_action(hint_action_, device);
        if (glyph.kind != PromptGlyphKind::None) {
            const std::string suffix = hint_.empty() ? std::string() : (" " + hint_);
            const real_t hint_w = measure_prompt_line("", glyph, suffix, 1);
            draw_prompt_line(canvas, {width - 8 - hint_w, 8}, "", glyph, suffix, 1,
                             Color{130, 140, 160, 255}, Color{220, 230, 240, 255});
        }
    } else if (!hint_.empty()) {
        canvas.draw_text({width - 8 - 8 * static_cast<real_t>(hint_.size()), 8}, hint_,
                         Color{130, 140, 160, 255});
    }
}

std::string active_local_service_url(const SceneTree* tree) {
    if (!tree) return {};
    if (tree->online && tree->online->is_signed_in()) {
        const std::string url = tree->online->get_service_url();
        if (is_local_service_url(url)) return url;
    }
    if (is_local_service_url(tree->service_url_override)) return tree->service_url_override;
    return {};
}

void draw_local_service_badge(Canvas& canvas, const SceneTree* tree) {
    std::string url = active_local_service_url(tree);
    if (url.empty()) return;
    if (url.rfind("http://", 0) == 0) url.erase(0, 7);
    for (char& ch : url) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    const std::string label = "LOCAL GS  " + url;
    const real_t x = 12.0f;
    const real_t y = std::max(4.0f, tree->viewport_size.y - 22.0f);
    const real_t w = 16.0f + 8.0f * static_cast<real_t>(label.size());
    const real_t h = 18.0f;
    canvas.set_transform({});
    canvas.fill_rect({x, y}, {w, h}, Color{48, 34, 14, 230});
    canvas.stroke_rect({x, y}, {w, h}, Color{235, 170, 64, 255});
    canvas.draw_text({x + 8.0f, y + 5.0f}, label, Color{255, 210, 110, 255}, 1);
}

void DebugToggles::_physics_process(double delta) {
    (void)delta;
    SceneTree* tree = get_tree();
    if (tree->input().is_action_just_pressed("debug_collisions")) {
        tree->debug_collisions = !tree->debug_collisions;
    }
}

void register_common_types(NodeRegistry& registry) {
    registry.add<Level>("Level");
    registry.add<Match>("Match");
    registry.add<Events>("Events");
    registry.add<Score>("Score");
    registry.add<Lives>("Lives");
    registry.add<PlayerHealth>("PlayerHealth");
    registry.add<Block>("Block");
    registry.add<Pickup>("Pickup");
    registry.add<TouchControls>("TouchControls");
    registry.add<Hud>("Hud");
    registry.add<DebugToggles>("DebugToggles");
    register_pause_menu_type(registry);
}

}  // namespace pocket

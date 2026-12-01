#include "game/common.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "engine/scene_tree.h"

namespace pocket {

Block::Block(std::string name, Vec2 center, Vec2 size, Color color, bool one_way)
    : StaticBody2D(std::move(name)), size_(size), color_(color), one_way_(one_way) {
    position = center;
    collision_layer = kLayerWorld;
    collision_mask = 0;  // static: looks for nothing
    auto* shape = add_child<CollisionShape2D>(Shape2D::rectangle(size));
    shape->one_way_collision = one_way;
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

Pickup::Pickup(Vec2 center, GameState* state, int value)
    : Area2D("Pickup"), state_(state), value_(value) {
    position = center;
    collision_layer = kLayerPickup;
    collision_mask = kLayerPlayer;
    add_child<CollisionShape2D>(Shape2D::circle(10));
}

void Pickup::_ready() {
    body_entered.connect([this](Node2D* body) {
        if (!body->is_in_group("players") || is_queued_for_deletion()) return;
        if (state_) state_->score += value_;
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
    // Only shown while touching; drawn in screen space (put it under a
    // CanvasLayer).
    if (!jump_ && !left_ && !right_) return;
    Vec2 screen = get_tree()->viewport_size;
    real_t zone = screen.y / 3;
    Color active{255, 255, 255, 40};
    if (jump_) canvas.fill_rect({0, 0}, {screen.x, zone}, active);
    if (left_) canvas.fill_rect({0, zone}, {screen.x / 2, screen.y - zone}, active);
    if (right_) canvas.fill_rect({screen.x / 2, zone}, {screen.x / 2, screen.y - zone}, active);
}

Hud::Hud(const GameState* state, std::string hint)
    : Node("Hud"), state_(state), hint_(std::move(hint)) {}

void Hud::_draw(Canvas& canvas) {
    char line[64];
    std::snprintf(line, sizeof line, "SCORE %04d  LIVES %d", state_->score, state_->lives);
    real_t width = get_tree()->viewport_size.x;
    canvas.fill_rect({0, 0}, {width, 24}, Color{10, 12, 20, 160});
    canvas.draw_text({8, 4}, line, Color{255, 230, 150, 255}, 2);
    canvas.draw_text({width - 8 - 16 * static_cast<real_t>(hint_.size()), 4}, hint_,
                     Color{130, 140, 160, 255}, 2);
}

void DebugToggles::_physics_process(double delta) {
    (void)delta;
    SceneTree* tree = get_tree();
    if (tree->input().is_action_just_pressed("debug_collisions")) {
        tree->debug_collisions = !tree->debug_collisions;
    }
}

}  // namespace pocket

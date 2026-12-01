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
    canvas.fill_rect(-half, {size_.x, 1}, top);
    if (one_way_) canvas.fill_rect({-half.x, half.y - 1}, {size_.x, 1}, Color{20, 24, 34, 255});
}

Pickup::Pickup(Vec2 center, GameState* state, int value)
    : Area2D("Pickup"), state_(state), value_(value) {
    position = center;
    collision_layer = kLayerPickup;
    collision_mask = kLayerPlayer;
    add_child<CollisionShape2D>(Shape2D::circle(5));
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
    real_t bob = static_cast<real_t>(std::sin(time_ * 4.0)) * 1.5f;
    canvas.fill_circle({0, bob}, 4.5f, Color{240, 170, 50, 255});
    canvas.fill_circle({-1.5f, bob - 1.5f}, 1.5f, Color{255, 230, 150, 255});
}

namespace {
constexpr real_t kScreenWidth = 360;
constexpr real_t kScreenHeight = 240;
constexpr real_t kJumpZoneBottom = 80;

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
    bool touching = p.kind == PointerKind::Touch && p.down;
    bool in_jump_zone = touching && p.position.y < kJumpZoneBottom;
    set_action(input, "jump", jump_, in_jump_zone);
    set_action(input, "move_left", left_,
               touching && !in_jump_zone && p.position.x < kScreenWidth / 2);
    set_action(input, "move_right", right_,
               touching && !in_jump_zone && p.position.x >= kScreenWidth / 2);
}

void TouchControls::_draw(Canvas& canvas) {
    // Only shown while touching; drawn in screen space (put it under a
    // CanvasLayer).
    if (!jump_ && !left_ && !right_) return;
    Color active{255, 255, 255, 40};
    if (jump_) canvas.fill_rect({0, 0}, {kScreenWidth, kJumpZoneBottom}, active);
    if (left_) {
        canvas.fill_rect({0, kJumpZoneBottom}, {kScreenWidth / 2, kScreenHeight - kJumpZoneBottom},
                         active);
    }
    if (right_) {
        canvas.fill_rect({kScreenWidth / 2, kJumpZoneBottom},
                         {kScreenWidth / 2, kScreenHeight - kJumpZoneBottom}, active);
    }
}

Hud::Hud(const GameState* state, std::string hint)
    : Node("Hud"), state_(state), hint_(std::move(hint)) {}

void Hud::_draw(Canvas& canvas) {
    char line[64];
    std::snprintf(line, sizeof line, "SCORE %04d  LIVES %d", state_->score, state_->lives);
    canvas.fill_rect({0, 0}, {kScreenWidth, 12}, Color{10, 12, 20, 160});
    canvas.draw_text({4, 2}, line, Color{255, 230, 150, 255});
    canvas.draw_text({kScreenWidth - 4 - 8 * static_cast<real_t>(hint_.size()), 2}, hint_,
                     Color{130, 140, 160, 255});
}

void DebugToggles::_physics_process(double delta) {
    (void)delta;
    SceneTree* tree = get_tree();
    if (tree->input().is_action_just_pressed("debug_collisions")) {
        tree->debug_collisions = !tree->debug_collisions;
    }
}

}  // namespace pocket

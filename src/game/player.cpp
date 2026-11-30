#include "game/player.h"

#include <algorithm>

#include "engine/canvas.h"
#include "engine/scene_tree.h"

namespace pocket {

namespace {
constexpr real_t kHalfWidth = 6;
constexpr real_t kHeight = 14;
constexpr real_t kScreenWidth = 360;
}  // namespace

void Player::_ready() {
    add_to_group("players");
    position = {40, kFloorY};
}

void Player::_physics_process(double delta) {
    const Input& input = get_tree()->input();
    const real_t dt = static_cast<real_t>(delta);

    velocity.x = input.get_axis("move_left", "move_right") * kSpeed;

    if (on_floor && input.is_action_just_pressed("jump")) {
        velocity.y = -kJumpSpeed;
        on_floor = false;
        jumped.emit();
    }
    if (!on_floor) velocity.y += kGravity * dt;

    position += velocity * dt;
    position.x = std::clamp(position.x, kHalfWidth, kScreenWidth - kHalfWidth);

    if (position.y >= kFloorY) {
        position.y = kFloorY;
        velocity.y = 0;
        if (!on_floor) {
            on_floor = true;
            landed.emit();
        }
    }
}

void Player::_draw(Canvas& canvas) {
    // position is the player's feet.
    Vec2 top_left = position - Vec2{kHalfWidth, kHeight};
    canvas.fill_rect(top_left, {kHalfWidth * 2, kHeight}, Color{240, 180, 60, 255});
    canvas.fill_rect(top_left + Vec2{velocity.x < 0 ? 2.0f : 7.0f, 3}, {3, 3},
                     Color{30, 30, 40, 255});
}

}  // namespace pocket

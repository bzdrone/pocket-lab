#include "game/player.h"

#include "engine/scene_tree.h"

namespace pocket {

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

    if (position.y >= kFloorY) {
        position.y = kFloorY;
        velocity.y = 0;
        if (!on_floor) {
            on_floor = true;
            landed.emit();
        }
    }
}

}  // namespace pocket

#pragma once

#include "engine/node2d.h"
#include "engine/signal.h"

namespace pocket {

// A placeholder player: runs left and right and jumps on a flat floor.
// Screen coordinates, so +y is down.
class Player : public Node2D {
public:
    Player() : Node2D("Player") {}

    Signal<> jumped;
    Signal<> landed;

    Vec2 velocity{};
    bool on_floor = true;

    static constexpr real_t kSpeed = 90;       // px/s
    static constexpr real_t kJumpSpeed = 220;  // px/s
    static constexpr real_t kGravity = 600;    // px/s²
    static constexpr real_t kFloorY = 200;

protected:
    void _ready() override;
    void _physics_process(double delta) override;
    void _draw(Canvas& canvas) override;
};

}  // namespace pocket

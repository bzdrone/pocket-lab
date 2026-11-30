#pragma once

// Nodes for the SDL3 spike: touch controls, a pen trail and an input
// readout. They exist to show what input reaches the game on each device.

#include <vector>

#include "engine/canvas.h"
#include "engine/node2d.h"

namespace pocket {

// Touch the top third of the screen to jump; hold the left or right half
// below it to move. Must come before the Player in the tree so the
// actions are set before the player reads them in the same tick.
// (A touch release also releases a held key for the same action; fine
// for the spike.)
class TouchControls : public Node {
public:
    TouchControls() : Node("TouchControls") {}

protected:
    void _physics_process(double delta) override;
    void _draw(Canvas& canvas) override;

private:
    bool left_ = false;
    bool right_ = false;
    bool jump_ = false;
};

// The ground line.
class Floor : public Node2D {
public:
    Floor() : Node2D("Floor") {}

protected:
    void _draw(Canvas& canvas) override;
};

// Draws where the pen, mouse or finger goes while down; dot size follows
// pressure. The eraser end (or the C key) clears it.
class PenTrail : public Node {
public:
    PenTrail() : Node("PenTrail") {}

protected:
    void _process(double delta) override;
    void _draw(Canvas& canvas) override;

private:
    struct Dot {
        Vec2 position;
        real_t radius;
        Color color;
    };
    std::vector<Dot> dots_;
};

// Live readout of the pointer: kind, position, pressure, tilt, eraser.
class InputReadout : public Node {
public:
    InputReadout() : Node("InputReadout") {}

protected:
    void _draw(Canvas& canvas) override;
};

}  // namespace pocket

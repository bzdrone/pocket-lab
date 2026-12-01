#pragma once

// Pieces shared by the test scenes.

#include <string>

#include "engine/camera_2d.h"
#include "engine/canvas.h"
#include "engine/physics/area_2d.h"
#include "engine/physics/collision_object_2d.h"
#include "engine/physics/collision_shape_2d.h"
#include "engine/signal.h"

namespace pocket {

// Collision layers (bit values).
constexpr uint32_t kLayerWorld = 1u << 0;
constexpr uint32_t kLayerPlayer = 1u << 1;
constexpr uint32_t kLayerEnemy = 1u << 2;
constexpr uint32_t kLayerPickup = 1u << 3;

// Score and lives, shared by a scene's nodes and its HUD.
struct GameState {
    int score = 0;
    int lives = 3;
};

// A solid (or one-way) rectangle that draws itself.
class Block : public StaticBody2D {
public:
    Block(std::string name, Vec2 center, Vec2 size, Color color, bool one_way = false);

protected:
    void _draw(Canvas& canvas) override;

private:
    Vec2 size_;
    Color color_;
    bool one_way_;
};

// A collectable: adds `value` to the score when a player touches it,
// then frees itself.
class Pickup : public Area2D {
public:
    Pickup(Vec2 center, GameState* state, int value = 10);

    Signal<int> collected;

protected:
    void _ready() override;
    void _process(double delta) override;
    void _draw(Canvas& canvas) override;

private:
    GameState* state_;
    int value_;
    double time_ = 0;
};

// Touch the top third of the screen to jump; hold the left or right half
// below it to move. Put it before the player in the tree, so the actions
// are set before the player reads them in the same tick.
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

// Score, lives and a key hint, drawn in screen space. Add it under a
// CanvasLayer.
class Hud : public Node {
public:
    Hud(const GameState* state, std::string hint);

protected:
    void _draw(Canvas& canvas) override;

private:
    const GameState* state_;
    std::string hint_;
};

// F1 toggles the collision-shape view in every scene.
class DebugToggles : public Node {
public:
    DebugToggles() : Node("DebugToggles") {}

protected:
    void _physics_process(double delta) override;
};

}  // namespace pocket

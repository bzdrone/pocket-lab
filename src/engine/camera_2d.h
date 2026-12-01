#pragma once

#include "engine/node2d.h"

namespace pocket {

// Decides which part of the world is on screen, as in Godot. The current
// camera's global position is the centre of the screen, kept inside the
// limits. To follow something, make the camera its child.
//
// Simplifications: no zoom, rotation, smoothing or drag margins yet.
// The screen origin is rounded to whole pixels to keep pixel art crisp.
class Camera2D : public Node2D {
public:
    Camera2D() : Node2D("Camera2D") {}

    // The first enabled camera to enter the tree becomes current.
    bool enabled = true;
    real_t limit_left = -10000000;
    real_t limit_top = -10000000;
    real_t limit_right = 10000000;
    real_t limit_bottom = 10000000;

    void make_current();
    bool is_current() const;

    // Top-left corner of the visible area in world coordinates.
    Vec2 get_screen_origin(Vec2 viewport_size) const;

    Camera2D* as_camera2d() override { return this; }

protected:
    // enabled, limit_left, limit_top, limit_right, limit_bottom.
    bool _set(std::string_view key, const Value& value) override;
};

// Draws its children in screen space, over the world and unaffected by
// the camera: HUDs, radar, menus. Higher layers draw later (on top).
class CanvasLayer : public Node {
public:
    CanvasLayer() : Node("CanvasLayer") {}

    int layer = 1;
    Vec2 offset{};

    CanvasLayer* as_canvas_layer() override { return this; }

protected:
    // layer, offset.
    bool _set(std::string_view key, const Value& value) override;
};

}  // namespace pocket

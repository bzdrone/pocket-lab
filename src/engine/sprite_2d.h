#pragma once

#include <string>

#include "engine/canvas.h"
#include "engine/node2d.h"

namespace pocket {

// Draws one frame of a texture, as in Godot. The texture is a grid of
// `hframes` × `vframes` equal frames, numbered left to right, top to
// bottom; `frame` picks one. Centred on the node by default.
//
// The node's rotation turns the sprite around its centre. For
// pre-rotated sprite sheets (a column per heading), choose the nearest
// column and rotate by the remainder, so turns look smooth.
class Sprite2D : public Node2D {
public:
    Sprite2D() : Node2D("Sprite2D") {}

    std::string texture;  // e.g. "res://assets/sprites/units.png"
    int hframes = 1;
    int vframes = 1;
    int frame = 0;
    bool centered = true;
    Vec2 offset{};
    Color modulate{};  // white: drawn as is

    // Column and row of the current frame, and setting them.
    int get_frame_column() const { return hframes > 0 ? frame % hframes : 0; }
    int get_frame_row() const { return hframes > 0 ? frame / hframes : 0; }
    void set_frame_coords(int column, int row) { frame = row * hframes + column; }

    Sprite2D* as_sprite2d() override { return this; }

protected:
    void _draw(Canvas& canvas) override;
    // texture, hframes, vframes, frame, centered, offset, modulate.
    bool _set(std::string_view key, const Value& value) override;
};

}  // namespace pocket

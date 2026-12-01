#pragma once

#include "engine/math.h"

namespace pocket {

// A collision shape's geometry: an axis-aligned rectangle or a circle,
// centred on the CollisionShape2D's global position. Godot uses Shape2D
// resources; here it is a plain value.
//
// Simplification: rotation and scale are ignored for collision.
// Rectangles stay upright; rotating vehicles should use circles.
struct Shape2D {
    enum class Type { Rectangle, Circle };

    Type type = Type::Rectangle;
    Vec2 size{16, 16};  // rectangle: full width and height
    real_t radius = 8;  // circle

    static Shape2D rectangle(Vec2 size) { return {Type::Rectangle, size, 0}; }
    static Shape2D circle(real_t radius) { return {Type::Circle, {}, radius}; }

    // Half the smallest dimension: the largest step that can't skip
    // through an equally thin shape.
    real_t min_half_extent() const;
};

// How two overlapping shapes separate: move A by normal * depth.
struct Contact {
    Vec2 normal{};  // unit length, pointing from B towards A
    real_t depth = 0;
};

// Returns true and fills `out` if shape `a` centred at `pa` overlaps
// shape `b` centred at `pb`. Shapes that only touch do not overlap.
bool collide_shapes(const Shape2D& a, Vec2 pa, const Shape2D& b, Vec2 pb, Contact* out);

}  // namespace pocket

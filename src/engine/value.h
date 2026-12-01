#pragma once

#include <cstdint>
#include <string>

#include "engine/canvas.h"
#include "engine/math.h"
#include "engine/physics/shape_2d.h"

namespace pocket {

// A property value read from a scene file: a slim stand-in for Godot's
// Variant, covering only the types scene files use.
//
//   true / false            Bool
//   12, -3.5, 1e3           Number
//   "text"                  String
//   Vector2(x, y)           Vector2
//   Color8(r, g, b[, a])    Color, 0-255 per channel (as GDScript's Color8)
//   Color(r, g, b[, a])     Color, 0-1 per channel (as Godot's Color)
//   Rectangle(w, h)         Shape (Godot uses a RectangleShape2D resource)
//   Circle(r)               Shape (Godot uses a CircleShape2D resource)
struct Value {
    enum class Type { Bool, Number, String, Vector2, Color, Shape };

    Type type = Type::Number;
    bool boolean = false;
    double number = 0;
    std::string string;
    Vec2 vector{};
    Color color{};
    Shape2D shape{};

    static Value of(double n) {
        Value v;
        v.type = Type::Number;
        v.number = n;
        return v;
    }
    static Value of(Vec2 vec) {
        Value v;
        v.type = Type::Vector2;
        v.vector = vec;
        return v;
    }

    // Each get() succeeds only for a matching type, leaving `out`
    // untouched otherwise. Integers must be whole numbers.
    bool get(bool* out) const;
    bool get(real_t* out) const;
    bool get(double* out) const;
    bool get(int* out) const;
    bool get(uint32_t* out) const;
    bool get(std::string* out) const;
    bool get(Vec2* out) const;
    bool get(Color* out) const;
    bool get(Shape2D* out) const;
};

}  // namespace pocket

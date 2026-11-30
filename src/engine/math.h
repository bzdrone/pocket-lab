#pragma once

#include <cmath>

namespace pocket {

// The simulation's number type. Kept as one alias so the simulation can
// move to fixed-point later without touching every file (see PLAN.md).
using real_t = float;

struct Vec2 {
    real_t x = 0;
    real_t y = 0;

    constexpr Vec2() = default;
    constexpr Vec2(real_t x_, real_t y_) : x(x_), y(y_) {}

    constexpr Vec2 operator+(Vec2 o) const { return {x + o.x, y + o.y}; }
    constexpr Vec2 operator-(Vec2 o) const { return {x - o.x, y - o.y}; }
    constexpr Vec2 operator*(real_t s) const { return {x * s, y * s}; }
    constexpr Vec2 operator/(real_t s) const { return {x / s, y / s}; }
    constexpr Vec2 operator-() const { return {-x, -y}; }
    constexpr Vec2& operator+=(Vec2 o) { x += o.x; y += o.y; return *this; }
    constexpr Vec2& operator-=(Vec2 o) { x -= o.x; y -= o.y; return *this; }
    constexpr Vec2& operator*=(real_t s) { x *= s; y *= s; return *this; }
    constexpr bool operator==(const Vec2&) const = default;

    constexpr real_t dot(Vec2 o) const { return x * o.x + y * o.y; }
    real_t length() const { return std::sqrt(x * x + y * y); }
    Vec2 normalized() const {
        real_t len = length();
        return len > 0 ? Vec2{x / len, y / len} : Vec2{};
    }
    Vec2 rotated(real_t angle) const {
        real_t c = std::cos(angle);
        real_t s = std::sin(angle);
        return {x * c - y * s, x * s + y * c};
    }
};

constexpr Vec2 operator*(real_t s, Vec2 v) { return v * s; }

// A 2D affine transform, as in Godot: two basis columns and an origin.
// Y points down, so a positive rotation turns clockwise on screen.
struct Transform2D {
    Vec2 x{1, 0};
    Vec2 y{0, 1};
    Vec2 origin{};

    static Transform2D from(Vec2 position, real_t rotation, Vec2 scale) {
        real_t c = std::cos(rotation);
        real_t s = std::sin(rotation);
        Transform2D t;
        t.x = Vec2{c, s} * scale.x;
        t.y = Vec2{-s, c} * scale.y;
        t.origin = position;
        return t;
    }

    constexpr Vec2 basis_xform(Vec2 v) const { return x * v.x + y * v.y; }
    constexpr Vec2 xform(Vec2 v) const { return basis_xform(v) + origin; }

    constexpr Transform2D operator*(const Transform2D& o) const {
        Transform2D r;
        r.x = basis_xform(o.x);
        r.y = basis_xform(o.y);
        r.origin = xform(o.origin);
        return r;
    }
};

}  // namespace pocket

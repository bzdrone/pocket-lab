#pragma once

#include <cstdint>
#include <string_view>

#include "engine/math.h"

namespace pocket {

struct Color {
    uint8_t r = 255;
    uint8_t g = 255;
    uint8_t b = 255;
    uint8_t a = 255;
};

// Where nodes draw, from their _draw() callback. The platform supplies
// the implementation. Coordinates are game-screen pixels (360×240),
// not local to the node as in Godot.
class Canvas {
public:
    virtual ~Canvas() = default;

    virtual void fill_rect(Vec2 position, Vec2 size, Color color) = 0;
    virtual void draw_line(Vec2 from, Vec2 to, Color color) = 0;
    virtual void fill_circle(Vec2 center, real_t radius, Color color) = 0;
    // 8×8-pixel debug font.
    virtual void draw_text(Vec2 position, std::string_view text, Color color) = 0;
};

}  // namespace pocket

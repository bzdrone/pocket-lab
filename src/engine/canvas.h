#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

#include "engine/math.h"

namespace pocket {

struct Color {
    uint8_t r = 255;
    uint8_t g = 255;
    uint8_t b = 255;
    uint8_t a = 255;
};

// Where nodes draw, from their _draw() callback. As in Godot, drawing is
// in the node's local coordinates: before each _draw the scene tree sets
// the canvas transform to the node's global transform combined with the
// camera, so a node draws around its own origin and rotation, parents
// and the camera apply automatically.
//
// Platforms implement the backend_* primitives, which take screen pixels.
class Canvas {
public:
    virtual ~Canvas() = default;

    void set_transform(const Transform2D& transform) { transform_ = transform; }
    const Transform2D& get_transform() const { return transform_; }

    void fill_rect(Vec2 position, Vec2 size, Color color);
    void stroke_rect(Vec2 position, Vec2 size, Color color);
    void draw_line(Vec2 from, Vec2 to, Color color);
    void fill_circle(Vec2 center, real_t radius, Color color);
    void stroke_circle(Vec2 center, real_t radius, Color color);
    // Convex polygons only (drawn as a triangle fan).
    void fill_polygon(const Vec2* points, int count, Color color);
    // 8×8-pixel debug font, enlarged by a whole-number `scale`. Only the
    // position is transformed: text never rotates or follows the
    // transform's scale.
    void draw_text(Vec2 position, std::string_view text, Color color, int scale = 1);

protected:
    virtual void backend_fill_rect(Vec2 position, Vec2 size, Color color) = 0;
    virtual void backend_line(Vec2 from, Vec2 to, Color color) = 0;
    virtual void backend_fill_convex(const Vec2* points, int count, Color color) = 0;
    virtual void backend_text(Vec2 position, std::string_view text, Color color, int scale) = 0;

private:
    bool is_axis_aligned() const { return transform_.x.y == 0 && transform_.y.x == 0; }
    int circle_segments(real_t screen_radius) const;

    Transform2D transform_;
    std::vector<Vec2> scratch_;
};

}  // namespace pocket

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

    // --- Textures ---
    // Textures are named by path; "res://" means the folder the game was
    // installed in, as in Godot. The platform loads each on first use.
    // Size in pixels, or (0, 0) if the texture can't be loaded.
    Vec2 get_texture_size(std::string_view path);
    // Draws the part of a texture at `source` (`source_size` pixels) into
    // the rectangle at `position` (`size`), through the canvas transform,
    // tinted by `modulate` (white leaves it unchanged).
    void draw_texture_region(std::string_view path, Vec2 source, Vec2 source_size, Vec2 position,
                             Vec2 size, Color modulate = Color{});

protected:
    virtual void backend_fill_rect(Vec2 position, Vec2 size, Color color) = 0;
    virtual void backend_line(Vec2 from, Vec2 to, Color color) = 0;
    virtual void backend_fill_convex(const Vec2* points, int count, Color color) = 0;
    virtual void backend_text(Vec2 position, std::string_view text, Color color, int scale) = 0;
    // Returns a handle for the texture at `path` and its size, or -1 if it
    // can't be loaded. Backends without textures keep these defaults.
    virtual int backend_texture(std::string_view path, Vec2* size) {
        (void)path;
        (void)size;
        return -1;
    }
    // Draws a texture region into a quad; corners are in screen pixels,
    // clockwise from the region's top-left.
    virtual void backend_draw_texture(int texture, Vec2 source, Vec2 source_size,
                                      const Vec2 corners[4], Color modulate) {
        (void)texture;
        (void)source;
        (void)source_size;
        (void)corners;
        (void)modulate;
    }

private:
    bool is_axis_aligned() const { return transform_.x.y == 0 && transform_.y.x == 0; }
    int circle_segments(real_t screen_radius) const;

    Transform2D transform_;
    std::vector<Vec2> scratch_;
};

}  // namespace pocket

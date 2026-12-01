#include "engine/canvas.h"

#include <algorithm>
#include <cmath>

namespace pocket {

namespace {
constexpr real_t kTau = 6.28318530718f;
}

void Canvas::fill_rect(Vec2 position, Vec2 size, Color color) {
    if (is_axis_aligned()) {
        // Keep upright rectangles as rectangles: crisp pixel edges.
        Vec2 a = transform_.xform(position);
        Vec2 b = transform_.xform(position + size);
        Vec2 lo{std::min(a.x, b.x), std::min(a.y, b.y)};
        Vec2 hi{std::max(a.x, b.x), std::max(a.y, b.y)};
        backend_fill_rect(lo, hi - lo, color);
        return;
    }
    Vec2 corners[4] = {position, position + Vec2{size.x, 0}, position + size,
                       position + Vec2{0, size.y}};
    fill_polygon(corners, 4, color);
}

void Canvas::stroke_rect(Vec2 position, Vec2 size, Color color) {
    Vec2 a = position;
    Vec2 b = position + Vec2{size.x, 0};
    Vec2 c = position + size;
    Vec2 d = position + Vec2{0, size.y};
    draw_line(a, b, color);
    draw_line(b, c, color);
    draw_line(c, d, color);
    draw_line(d, a, color);
}

void Canvas::draw_line(Vec2 from, Vec2 to, Color color) {
    backend_line(transform_.xform(from), transform_.xform(to), color);
}

int Canvas::circle_segments(real_t screen_radius) const {
    return std::clamp(static_cast<int>(screen_radius * 1.5f), 8, 48);
}

void Canvas::fill_circle(Vec2 center, real_t radius, Color color) {
    real_t screen_radius = radius * transform_.x.length();
    if (screen_radius < 1) {
        Vec2 c = transform_.xform(center);
        backend_fill_rect(c - Vec2{0.5f, 0.5f}, {1, 1}, color);
        return;
    }
    int n = circle_segments(screen_radius);
    scratch_.clear();
    for (int i = 0; i < n; ++i) {
        real_t angle = kTau * static_cast<real_t>(i) / static_cast<real_t>(n);
        scratch_.push_back(transform_.xform(center + Vec2{std::cos(angle), std::sin(angle)} * radius));
    }
    backend_fill_convex(scratch_.data(), n, color);
}

void Canvas::stroke_circle(Vec2 center, real_t radius, Color color) {
    int n = circle_segments(radius * transform_.x.length());
    Vec2 prev = center + Vec2{radius, 0};
    for (int i = 1; i <= n; ++i) {
        real_t angle = kTau * static_cast<real_t>(i) / static_cast<real_t>(n);
        Vec2 next = center + Vec2{std::cos(angle), std::sin(angle)} * radius;
        draw_line(prev, next, color);
        prev = next;
    }
}

void Canvas::fill_polygon(const Vec2* points, int count, Color color) {
    if (count < 3) return;
    scratch_.clear();
    for (int i = 0; i < count; ++i) scratch_.push_back(transform_.xform(points[i]));
    backend_fill_convex(scratch_.data(), count, color);
}

Vec2 Canvas::get_texture_size(std::string_view path) {
    Vec2 size;
    return backend_texture(path, &size) >= 0 ? size : Vec2{};
}

void Canvas::draw_texture_region(std::string_view path, Vec2 source, Vec2 source_size, Vec2 position,
                                 Vec2 size, Color modulate) {
    Vec2 texture_size;
    int texture = backend_texture(path, &texture_size);
    if (texture < 0) return;
    Vec2 corners[4] = {transform_.xform(position), transform_.xform(position + Vec2{size.x, 0}),
                       transform_.xform(position + size), transform_.xform(position + Vec2{0, size.y})};
    if (is_axis_aligned()) {
        // Upright sprites land on whole pixels, so they stay sharp as they move.
        Vec2 snap{std::round(corners[0].x) - corners[0].x, std::round(corners[0].y) - corners[0].y};
        for (Vec2& c : corners) c += snap;
    }
    backend_draw_texture(texture, source, source_size, corners, modulate);
}

void Canvas::draw_text(Vec2 position, std::string_view text, Color color, int scale) {
    backend_text(transform_.xform(position), text, color, std::max(1, scale));
}

}  // namespace pocket

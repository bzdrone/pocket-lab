#include "engine/physics/shape_2d.h"

#include <algorithm>
#include <cmath>

namespace pocket {

real_t Shape2D::min_half_extent() const {
    if (type == Type::Circle) return radius;
    return std::min(size.x, size.y) / 2;
}

namespace {

bool rect_rect(Vec2 half_a, Vec2 pa, Vec2 half_b, Vec2 pb, Contact* out) {
    Vec2 d = pa - pb;
    real_t overlap_x = half_a.x + half_b.x - std::fabs(d.x);
    real_t overlap_y = half_a.y + half_b.y - std::fabs(d.y);
    if (overlap_x <= 0 || overlap_y <= 0) return false;
    if (overlap_x < overlap_y) {
        out->normal = {d.x < 0 ? -1.0f : 1.0f, 0};
        out->depth = overlap_x;
    } else {
        out->normal = {0, d.y < 0 ? -1.0f : 1.0f};
        out->depth = overlap_y;
    }
    return true;
}

bool circle_circle(real_t ra, Vec2 pa, real_t rb, Vec2 pb, Contact* out) {
    Vec2 d = pa - pb;
    real_t reach = ra + rb;
    real_t dist_sq = d.dot(d);
    if (dist_sq >= reach * reach) return false;
    real_t dist = std::sqrt(dist_sq);
    out->normal = dist > 0 ? d / dist : Vec2{0, -1};
    out->depth = reach - dist;
    return true;
}

// Circle (A) against rectangle (B).
bool circle_rect(real_t radius, Vec2 pc, Vec2 half, Vec2 pr, Contact* out) {
    Vec2 local = pc - pr;
    Vec2 closest{std::clamp(local.x, -half.x, half.x), std::clamp(local.y, -half.y, half.y)};
    bool inside = closest == local;
    if (!inside) {
        Vec2 v = local - closest;
        real_t dist_sq = v.dot(v);
        if (dist_sq >= radius * radius) return false;
        real_t dist = std::sqrt(dist_sq);
        out->normal = v / dist;
        out->depth = radius - dist;
        return true;
    }
    // Centre inside the rectangle: push out through the nearest side.
    real_t to_x = half.x - std::fabs(local.x);
    real_t to_y = half.y - std::fabs(local.y);
    if (to_x < to_y) {
        out->normal = {local.x < 0 ? -1.0f : 1.0f, 0};
        out->depth = to_x + radius;
    } else {
        out->normal = {0, local.y < 0 ? -1.0f : 1.0f};
        out->depth = to_y + radius;
    }
    return true;
}

}  // namespace

bool collide_shapes(const Shape2D& a, Vec2 pa, const Shape2D& b, Vec2 pb, Contact* out) {
    using Type = Shape2D::Type;
    if (a.type == Type::Rectangle && b.type == Type::Rectangle) {
        return rect_rect(a.size / 2, pa, b.size / 2, pb, out);
    }
    if (a.type == Type::Circle && b.type == Type::Circle) {
        return circle_circle(a.radius, pa, b.radius, pb, out);
    }
    if (a.type == Type::Circle) {
        return circle_rect(a.radius, pa, b.size / 2, pb, out);
    }
    // Rectangle (A) against circle (B): solve the other way round, flip.
    if (!circle_rect(b.radius, pb, a.size / 2, pa, out)) return false;
    out->normal = -out->normal;
    return true;
}

}  // namespace pocket

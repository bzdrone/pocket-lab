#pragma once

#include <algorithm>
#include <cmath>
#include <string>

#include "engine/canvas.h"
#include "engine/physics/collision_shape_2d.h"
#include "engine/scene_tree.h"
#include "engine/value.h"
#include "game/common.h"

namespace pocket {

// The origin is the northwest intersection. Every block has a pavement
// border and nine lots. The same lot selection builds collision and art.
class WheelsUpTown : public StaticBody2D {
public:
    WheelsUpTown() : StaticBody2D("WheelsUpTown") {}

    Vec2 crossing(Vec2 point) const {
        const Vec2 start = get_global_position();
        const Vec2 cell = (point - start) / spacing_;
        return start + Vec2{std::clamp(std::round(cell.x), 0.0f, columns_ - 1.0f),
                            std::clamp(std::round(cell.y), 0.0f, rows_ - 1.0f)} * spacing_;
    }
    int columns() const { return columns_; }
    int rows() const { return rows_; }
    real_t spacing() const { return spacing_; }

protected:
    bool _set(std::string_view key, const Value& value) override {
        if (key == "columns") return value.get(&columns_) && columns_ > 0;
        if (key == "rows") return value.get(&rows_) && rows_ > 0;
        if (key == "spacing") return value.get(&spacing_) && spacing_ >= 480;
        if (key == "town_sheet") return value.get(&town_);
        if (key == "main_sheet") return value.get(&main_);
        return StaticBody2D::_set(key, value);
    }

    void _ready() override {
        for (int y = -1; y < rows_; ++y) {
            for (int x = -1; x < columns_; ++x) {
                for (int i = 0; i < 9; ++i) {
                    const Vec2 p = lot(x, y, i);
                    if (!in_bounds(p) || !solid(tile(x, y, i))) continue;
                    auto* shape = add_child<CollisionShape2D>(Shape2D::rectangle({88, 72}));
                    shape->position = p;
                }
            }
        }
    }

    void _draw(Canvas& canvas) override {
        constexpr Color asphalt{68, 72, 79};
        constexpr Color paint{230, 226, 204};
        const Vec2 extent{(columns_ - 1) * spacing_, (rows_ - 1) * spacing_};
        const Vec2 margin{spacing_ / 2, spacing_ / 2};
        const Vec2 view = -canvas.get_transform().origin;
        const Vec2 screen = get_tree()->viewport_size;
        const Vec2 size = extent + margin * 2;
        if (view.x > extent.x + margin.x || view.y > extent.y + margin.y) return;
        canvas.fill_rect(-margin, size, {169, 165, 140});
        for (int x = 0; x < columns_; ++x) {
            const real_t u = x * spacing_;
            canvas.fill_rect({u - 50, -margin.y}, {100, size.y}, asphalt);
        }
        for (int y = 0; y < rows_; ++y) {
            const real_t v = y * spacing_;
            canvas.fill_rect({-margin.x, v - 50}, {size.x, 100}, asphalt);
        }

        for (int y = -1; y < rows_; ++y) {
            for (int x = -1; x < columns_; ++x) {
                const Vec2 p{x * spacing_, y * spacing_};
                if (p.x + spacing_ + 80 < view.x || p.y + spacing_ + 80 < view.y ||
                    p.x > view.x + screen.x + 80 || p.y > view.y + screen.y + 80) continue;
                const Vec2 a = p + Vec2{64, 64};
                const Vec2 b = p + Vec2{spacing_ - 64, spacing_ - 64};
                const Vec2 lo{std::max(a.x, -margin.x), std::max(a.y, -margin.y)};
                const Vec2 hi{std::min(b.x, extent.x + margin.x), std::min(b.y, extent.y + margin.y)};
                canvas.fill_rect(lo, hi - lo, {124, 151, 85});
                for (int i = 0; i < 9; ++i) {
                    const Vec2 center = lot(x, y, i);
                    if (!in_bounds(center)) continue;
                    const int frame = tile(x, y, i);
                    const Vec2 src{120.0f * (frame % 4), 120.0f * ((frame % 8) / 4)};
                    canvas.draw_texture_region(frame < 8 ? town_ : main_, src, {120, 120},
                                               center - Vec2{60, 60}, {120, 120});
                    const Vec2 tree = center + Vec2{(i % 2 ? 52.0f : -52.0f), 43};
                    canvas.fill_circle(tree + Vec2{6, 8}, 12, {43, 55, 42, 95});
                    canvas.fill_circle(tree, 12, {54, 103, 52});
                    canvas.fill_circle(tree - Vec2{3, 3}, 8, {89, 139, 65});
                }
                if (x < 0 || y < 0) continue;
                for (int sign : {-1, 1}) {
                    for (int m = -40; m < 45; m += 10) {
                        canvas.fill_rect(p + Vec2{sign * 58.0f - 6, m - 2.0f}, {12, 5}, paint);
                        canvas.fill_rect(p + Vec2{m - 2.0f, sign * 58.0f - 6}, {5, 12}, paint);
                    }
                    for (real_t d = 88; d < spacing_ / 2; d += 48) {
                        canvas.fill_rect(p + Vec2{sign * d - 11, -1}, {22, 2}, {224, 186, 95});
                        canvas.fill_rect(p + Vec2{-1, sign * d - 11}, {2, 22}, {224, 186, 95});
                    }
                }
            }
        }
    }

private:
    Vec2 lot(int x, int y, int i) const {
        const real_t pitch = (spacing_ - 128) / 3;
        return {x * spacing_ + 64 + (i % 3 + 0.5f) * pitch,
                y * spacing_ + 64 + (i / 3 + 0.5f) * pitch};
    }
    bool in_bounds(Vec2 p) const {
        return p.x >= -spacing_ / 2 && p.x < (columns_ - 0.5f) * spacing_ &&
               p.y >= -spacing_ / 2 && p.y < (rows_ - 0.5f) * spacing_;
    }
    static int tile(int x, int y, int i) {
        // Mix the lot coordinates for stable variation with no runtime RNG.
        unsigned seed = (x + 2) * 73856093u ^ (y + 2) * 19349663u ^ (i + 1) * 83492791u;
        seed ^= seed >> 13;
        return static_cast<int>(seed % 16);
    }
    static bool solid(int frame) { return frame != 3 && frame != 4 && frame != 8 && frame != 15; }

    int columns_ = 0;
    int rows_ = 0;
    real_t spacing_ = 520;
    std::string town_;
    std::string main_;
};

class WheelsUpHangar : public Block {
protected:
    bool _set(std::string_view key, const Value& value) override {
        if (key == "size" && !value.get(&roof_)) return false;
        return Block::_set(key, value);
    }
    void _draw(Canvas& canvas) override {
        const Vec2 p = -roof_ / 2;
        canvas.fill_rect(p + Vec2{12, 16}, roof_, {40, 47, 32, 90});
        canvas.fill_rect(p, roof_, {89, 100, 90});
        canvas.fill_rect(p, {roof_.x / 2, roof_.y}, {153, 162, 142});
        for (real_t y = 6; y < roof_.y; y += 12)
            canvas.fill_rect(p + Vec2{0, y}, {roof_.x, 2}, {56, 65, 65, 48});
        canvas.fill_rect({-2, p.y}, {4, roof_.y}, {193, 195, 170});
        for (int side : {-1, 1})
            canvas.fill_rect({side * roof_.x * 0.27f - 9, p.y + 10}, {18, roof_.y - 20}, {64, 81, 87});
    }
private:
    Vec2 roof_{};
};

}  // namespace pocket

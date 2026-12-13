#pragma once

#include <cmath>
#include <numbers>

#include "engine/canvas.h"

namespace pocket {

// Rows of wheels-up-ground-40.png, in sheet order.
enum class GroundPose {
    Drive, Brake,
    CruiserRed, CruiserBlue, CruiserOff,
    JeepRed, JeepAmber, JeepOff,
    Stand, StepLeft, StepRight
};

inline void draw_ground_sprite(Canvas& canvas, std::string_view texture, GroundPose pose, real_t heading) {
    constexpr int headings = 32;
    constexpr real_t step = 2 * std::numbers::pi_v<real_t> / headings;
    constexpr Vec2 cell{54, 54};
    const int nearest = static_cast<int>(std::round(heading / step));
    const int column = (nearest % headings + headings) % headings;
    const Vec2 source{cell.x * column, cell.y * static_cast<int>(pose)};

    // The body already rotates the canvas. Cancel the cell's baked heading
    // so only the small angle between it and the actual heading remains.
    const Transform2D body = canvas.get_transform();
    canvas.set_transform(body * Transform2D::from({}, -nearest * step, {1, 1}));
    canvas.draw_texture_region(texture, source, cell, cell * -0.5f, cell);
    canvas.set_transform(body);
}

}  // namespace pocket

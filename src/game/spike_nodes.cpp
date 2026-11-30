#include "game/spike_nodes.h"

#include <algorithm>
#include <cstdio>

#include "engine/scene_tree.h"
#include "game/player.h"

namespace pocket {

namespace {
constexpr real_t kScreenWidth = 360;
constexpr real_t kJumpZoneBottom = 80;

void set_action(Input& input, const char* action, bool& held, bool want) {
    if (want != held) {
        input.set_action_strength(action, want ? 1 : 0);
        held = want;
    }
}

const char* kind_name(PointerKind kind) {
    switch (kind) {
        case PointerKind::Mouse: return "mouse";
        case PointerKind::Touch: return "touch";
        case PointerKind::Pen: return "pen";
        default: return "none";
    }
}
}  // namespace

void TouchControls::_physics_process(double delta) {
    (void)delta;
    Input& input = get_tree()->input();
    const PointerState& p = input.pointer();
    bool touching = p.kind == PointerKind::Touch && p.down;
    bool in_jump_zone = touching && p.position.y < kJumpZoneBottom;
    set_action(input, "jump", jump_, in_jump_zone);
    set_action(input, "move_left", left_,
               touching && !in_jump_zone && p.position.x < kScreenWidth / 2);
    set_action(input, "move_right", right_,
               touching && !in_jump_zone && p.position.x >= kScreenWidth / 2);
}

void TouchControls::_draw(Canvas& canvas) {
    Color zone{255, 255, 255, 18};
    Color active{255, 255, 255, 50};
    canvas.fill_rect({0, 0}, {kScreenWidth, kJumpZoneBottom}, jump_ ? active : zone);
    canvas.fill_rect({0, kJumpZoneBottom}, {kScreenWidth / 2, 240 - kJumpZoneBottom},
                     left_ ? active : Color{0, 0, 0, 0});
    canvas.fill_rect({kScreenWidth / 2, kJumpZoneBottom},
                     {kScreenWidth / 2, 240 - kJumpZoneBottom},
                     right_ ? active : Color{0, 0, 0, 0});
    canvas.draw_text({4, 4}, "touch: top = jump, sides = move", Color{150, 160, 180, 255});
    canvas.draw_text({4, 14}, "keys: arrows/A/D, space; Esc quits", Color{150, 160, 180, 255});
}

void Floor::_draw(Canvas& canvas) {
    canvas.fill_rect({0, Player::kFloorY}, {kScreenWidth, 240 - Player::kFloorY},
                     Color{50, 60, 80, 255});
    canvas.draw_line({0, Player::kFloorY}, {kScreenWidth, Player::kFloorY},
                     Color{110, 130, 160, 255});
}

void PenTrail::_process(double delta) {
    (void)delta;
    const PointerState& p = get_tree()->input().pointer();
    if (!p.down || p.kind == PointerKind::Touch) return;  // touch drives the controls
    if (p.eraser) {
        dots_.clear();
        return;
    }
    real_t radius = 0.5f + p.pressure * 5;
    // Hue from tilt: X tilt shifts red, Y tilt shifts blue.
    auto channel = [](real_t tilt) {
        return static_cast<uint8_t>(std::clamp(128 + tilt * 1.4f, 0.0f, 255.0f));
    };
    Color color{channel(p.tilt.x), 200, channel(p.tilt.y), 255};
    if (p.kind == PointerKind::Mouse) color = Color{140, 200, 255, 255};
    if (dots_.size() < 4000) dots_.push_back({p.position, radius, color});
}

void PenTrail::_draw(Canvas& canvas) {
    for (const auto& d : dots_) canvas.fill_circle(d.position, d.radius, d.color);
}

void InputReadout::_draw(Canvas& canvas) {
    const PointerState& p = get_tree()->input().pointer();
    char line[96];
    std::snprintf(line, sizeof line, "%-5s %s  x%5.1f y%5.1f", kind_name(p.kind),
                  p.down ? "down" : "up  ", static_cast<double>(p.position.x),
                  static_cast<double>(p.position.y));
    canvas.draw_text({4, 28}, line, Color{220, 230, 240, 255});
    std::snprintf(line, sizeof line, "pressure %.3f  tilt %+5.1f %+5.1f  %s",
                  static_cast<double>(p.pressure), static_cast<double>(p.tilt.x),
                  static_cast<double>(p.tilt.y), p.eraser ? "ERASER" : "");
    canvas.draw_text({4, 38}, line, Color{220, 230, 240, 255});
    // Pressure bar.
    canvas.fill_rect({4, 50}, {100, 4}, Color{60, 70, 90, 255});
    canvas.fill_rect({4, 50}, {100 * p.pressure, 4}, Color{120, 220, 140, 255});
}

}  // namespace pocket

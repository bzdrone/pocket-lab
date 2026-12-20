#include "engine/input_prompts.h"

#include <cstring>

namespace pocket {

namespace {

struct FaceDotOffset {
    uint8_t mask;
    Vec2 dir;
};

constexpr FaceDotOffset kFaceDots[] = {
    {kFaceNorth, {0, -1}},
    {kFaceSouth, {0, 1}},
    {kFaceWest, {-1, 0}},
    {kFaceEast, {1, 0}},
};

}  // namespace

const char* input_device_name(InputDevice device) {
    switch (device) {
        case InputDevice::KeyboardMouse: return "KEYBOARD";
        case InputDevice::Gamepad: return "GAMEPAD";
        case InputDevice::Touch: return "TOUCH";
        case InputDevice::Pen: return "PEN";
    }
    return "KEYBOARD";
}

uint8_t gamepad_face_mask(const GamepadState& pad) {
    uint8_t mask = 0;
    if (pad.is_pressed(GamepadButton::South)) mask |= kFaceSouth;
    if (pad.is_pressed(GamepadButton::East)) mask |= kFaceEast;
    if (pad.is_pressed(GamepadButton::West)) mask |= kFaceWest;
    if (pad.is_pressed(GamepadButton::North)) mask |= kFaceNorth;
    return mask;
}

PromptGlyph prompt_for_action(std::string_view action, InputDevice device) {
    const bool pointer_touch = (device == InputDevice::Touch || device == InputDevice::Pen);
    if (action == "move_left" || action == "move_right") {
        if (pointer_touch) return {};
        const bool left = action == "move_left";
        if (device == InputDevice::Gamepad)
            return {left ? PromptGlyphKind::DpadLeft : PromptGlyphKind::DpadRight};
        return {left ? PromptGlyphKind::KeyLeft : PromptGlyphKind::KeyRight};
    }
    if (action == "restart") {
        if (device == InputDevice::Gamepad) return {PromptGlyphKind::Badge, "START", 0};
        if (pointer_touch) return {PromptGlyphKind::Text, "TAP", 0};
        return {PromptGlyphKind::Text, "R", 0};
    }
    if (action == "interact") {
        if (device == InputDevice::Gamepad) return {PromptGlyphKind::FaceDiamond, "", kFaceNorth};
        if (pointer_touch) return {};
        return {PromptGlyphKind::Text, "E", 0};
    }
    if (action == "servers") {
        if (device == InputDevice::Gamepad) return {PromptGlyphKind::Badge, "R", 0};
        if (pointer_touch) return {};
        return {PromptGlyphKind::Text, "B", 0};
    }
    if (action == "ui_accept") {
        if (device == InputDevice::Gamepad) return {PromptGlyphKind::FaceDiamond, "", kFaceSouth};
        return {PromptGlyphKind::Text, pointer_touch ? "TAP" : "ENTER", 0};
    }
    if (action == "ui_cancel") {
        if (device == InputDevice::Gamepad) return {PromptGlyphKind::FaceDiamond, "", kFaceEast};
        if (pointer_touch) return {};
        return {PromptGlyphKind::Text, "ESC", 0};
    }
    if (action == "fire") {
        if (device == InputDevice::Gamepad) return {PromptGlyphKind::FaceDiamond, "", kFaceSouth};
        if (pointer_touch) return {PromptGlyphKind::Text, "HOLD", 0};
        return {PromptGlyphKind::Text, "SPACE", 0};
    }
    if (action == "jump") {
        if (device == InputDevice::Gamepad) return {PromptGlyphKind::FaceDiamond, "", kFaceSouth};
        if (pointer_touch) return {PromptGlyphKind::Text, "TAP TOP", 0};
        return {PromptGlyphKind::Text, "SPACE", 0};
    }
    if (action == "debug_collisions") {
        if (device == InputDevice::KeyboardMouse) return {PromptGlyphKind::Text, "F1", 0};
        return {};
    }
    if (action == "left_bumper") {
        if (device == InputDevice::Gamepad) return {PromptGlyphKind::Badge, "L", 0};
        return {};
    }
    if (action == "right_bumper") {
        if (device == InputDevice::Gamepad) return {PromptGlyphKind::Badge, "R", 0};
        return {};
    }
    if (action == "switch_tyres") {
        if (device == InputDevice::Gamepad) return {PromptGlyphKind::Badge, "L", 0};
        if (pointer_touch) return {};
        return {PromptGlyphKind::Text, "T", 0};
    }
    if (action == "next_stage") {
        if (device == InputDevice::Gamepad) return {PromptGlyphKind::FaceDiamond, "", kFaceNorth};
        if (pointer_touch) return {};
        return {PromptGlyphKind::Text, "N", 0};
    }
    if (action == "handbrake") {
        if (device == InputDevice::Gamepad) return {PromptGlyphKind::Badge, "R", 0};
        if (pointer_touch) return {};
        return {PromptGlyphKind::Text, "SPACE", 0};
    }
    if (action == "accelerate") {
        if (device == InputDevice::Gamepad) return {PromptGlyphKind::FaceDiamond, "", kFaceSouth};
        if (pointer_touch) return {};
        return {PromptGlyphKind::Text, "UP", 0};
    }
    if (action == "brake") {
        if (device == InputDevice::Gamepad) return {PromptGlyphKind::FaceDiamond, "", kFaceEast};
        if (pointer_touch) return {};
        return {PromptGlyphKind::Text, "DOWN", 0};
    }
    if (action == "back") {
        if (device == InputDevice::Gamepad) return {PromptGlyphKind::Badge, "SELECT", 0};
        if (pointer_touch) return {};
        return {PromptGlyphKind::Text, "ESC", 0};
    }
    if (action == "pause") {
        if (device == InputDevice::Gamepad) return {PromptGlyphKind::Badge, "START", 0};
        if (pointer_touch) return {};
        return {PromptGlyphKind::Text, "ESC", 0};
    }
    return {};
}

void draw_face_diamond(Canvas& canvas, Vec2 center, real_t size, uint8_t active_mask,
                       Color active_color, Color outline_color) {
    const real_t offset = size * 0.30f;
    const real_t radius = size * 0.19f;
    constexpr Color kInactiveFill{20, 24, 34, 180};
    for (const FaceDotOffset& dot : kFaceDots) {
        const Vec2 p = center + dot.dir * offset;
        if ((active_mask & dot.mask) != 0) {
            canvas.fill_circle(p, radius, active_color);
        } else {
            canvas.fill_circle(p, radius, kInactiveFill);
            canvas.stroke_circle(p, radius, outline_color);
        }
    }
}

real_t measure_prompt_badge(std::string_view label, int scale) {
    const int s = scale < 1 ? 1 : scale;
    return static_cast<real_t>(8 * s) * static_cast<real_t>(label.size()) + static_cast<real_t>(6 * s);
}

void draw_prompt_badge(Canvas& canvas, Vec2 pos, std::string_view label, int scale,
                       Color text_color, Color border_color, Color fill_color) {
    const int s = scale < 1 ? 1 : scale;
    const real_t pad_x = static_cast<real_t>(3 * s);
    const real_t pad_y = static_cast<real_t>(2 * s);
    const real_t w = measure_prompt_badge(label, s);
    const real_t h = static_cast<real_t>(8 * s) + 2.0f * pad_y;
    const Vec2 box_pos{pos.x, pos.y - pad_y};
    canvas.fill_rect(box_pos, {w, h}, fill_color);
    canvas.stroke_rect(box_pos, {w, h}, border_color);
    canvas.draw_text({pos.x + pad_x, pos.y}, label, text_color, s);
}

real_t measure_prompt_glyph(const PromptGlyph& glyph, int scale) {
    const int s = scale < 1 ? 1 : scale;
    switch (glyph.kind) {
        case PromptGlyphKind::None:
            return 0;
        case PromptGlyphKind::Text: {
            const size_t len = glyph.text ? std::strlen(glyph.text) : 0;
            return static_cast<real_t>(8 * s) * static_cast<real_t>(len);
        }
        case PromptGlyphKind::Badge:
            return measure_prompt_badge(glyph.text ? glyph.text : "", s);
        case PromptGlyphKind::FaceDiamond:
            return static_cast<real_t>(11 * s);
        case PromptGlyphKind::KeyLeft:
        case PromptGlyphKind::KeyRight:
        case PromptGlyphKind::DpadLeft:
        case PromptGlyphKind::DpadRight:
            return static_cast<real_t>(24 * s);
    }
    return 0;
}

void draw_prompt_glyph(Canvas& canvas, Vec2 pos, const PromptGlyph& glyph, int scale,
                       Color text_color, Color accent_color) {
    const int s = scale < 1 ? 1 : scale;
    switch (glyph.kind) {
        case PromptGlyphKind::None:
            return;
        case PromptGlyphKind::Text:
            if (glyph.text && glyph.text[0] != '\0') {
                canvas.draw_text(pos, glyph.text, accent_color, s);
            }
            return;
        case PromptGlyphKind::Badge:
            draw_prompt_badge(canvas, pos, glyph.text ? glyph.text : "", s, text_color, accent_color,
                              Color{24, 30, 44, 210});
            return;
        case PromptGlyphKind::KeyLeft:
        case PromptGlyphKind::KeyRight: {
            const real_t u = static_cast<real_t>(s);
            const real_t dir = glyph.kind == PromptGlyphKind::KeyLeft ? -1.0f : 1.0f;
            const Vec2 center = pos + Vec2{12, 4} * u;
            canvas.stroke_rect(center - Vec2{12, 9} * u, Vec2{24, 18} * u, text_color);
            canvas.fill_rect(center - Vec2{6, 1} * u, Vec2{12, 2} * u, accent_color);
            const Vec2 head[] = {center + Vec2{7 * dir, 0} * u, center + Vec2{dir, -5} * u,
                                 center + Vec2{dir, 5} * u};
            canvas.fill_polygon(head, 3, accent_color);
            return;
        }
        case PromptGlyphKind::DpadLeft:
        case PromptGlyphKind::DpadRight: {
            const real_t u = static_cast<real_t>(s);
            const bool left = glyph.kind == PromptGlyphKind::DpadLeft;
            const Vec2 top = pos - Vec2{0, 8} * u;
            constexpr Color inactive{98, 118, 145, 255};
            canvas.fill_rect(top + Vec2{8, 0} * u, Vec2{8, 24} * u, inactive);
            canvas.fill_rect(top + Vec2{0, 8} * u, Vec2{24, 8} * u, inactive);
            canvas.fill_rect(top + Vec2{left ? 0.0f : 16.0f, 8} * u, Vec2{8, 8} * u, accent_color);
            return;
        }
        case PromptGlyphKind::FaceDiamond: {
            const real_t size = static_cast<real_t>(11 * s);
            const Vec2 center{pos.x + size * 0.5f, pos.y + static_cast<real_t>(4 * s)};
            draw_face_diamond(canvas, center, size, glyph.face_mask, accent_color, text_color);
            return;
        }
    }
}

real_t measure_prompt_line(std::string_view prefix, const PromptGlyph& glyph,
                           std::string_view suffix, int scale) {
    const int s = scale < 1 ? 1 : scale;
    const real_t char_w = static_cast<real_t>(8 * s);
    return char_w * static_cast<real_t>(prefix.size()) + measure_prompt_glyph(glyph, s) +
           char_w * static_cast<real_t>(suffix.size());
}

void draw_prompt_line(Canvas& canvas, Vec2 pos, std::string_view prefix, const PromptGlyph& glyph,
                      std::string_view suffix, int scale, Color text_color, Color accent_color) {
    const int s = scale < 1 ? 1 : scale;
    const real_t char_w = static_cast<real_t>(8 * s);
    real_t x = pos.x;
    if (!prefix.empty()) {
        canvas.draw_text({x, pos.y}, prefix, text_color, s);
        x += char_w * static_cast<real_t>(prefix.size());
    }
    if (glyph.kind != PromptGlyphKind::None) {
        draw_prompt_glyph(canvas, {x, pos.y}, glyph, s, accent_color, accent_color);
        x += measure_prompt_glyph(glyph, s);
    }
    if (!suffix.empty()) {
        canvas.draw_text({x, pos.y}, suffix, text_color, s);
    }
}

void draw_prompt_line_centered(Canvas& canvas, real_t viewport_width, real_t y,
                               std::string_view prefix, const PromptGlyph& glyph,
                               std::string_view suffix, int scale, Color text_color,
                               Color accent_color) {
    const real_t total_w = measure_prompt_line(prefix, glyph, suffix, scale);
    draw_prompt_line(canvas, {(viewport_width - total_w) * 0.5f, y}, prefix, glyph, suffix, scale,
                     text_color, accent_color);
}

}  // namespace pocket

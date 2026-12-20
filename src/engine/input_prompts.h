#pragma once

#include <cstdint>
#include <string_view>

#include "engine/canvas.h"
#include "engine/input.h"

namespace pocket {

enum class PromptGlyphKind : uint8_t {
    None, Text, Badge, FaceDiamond, KeyLeft, KeyRight, DpadLeft, DpadRight
};

constexpr uint8_t kFaceSouth = 1u << 0;
constexpr uint8_t kFaceEast = 1u << 1;
constexpr uint8_t kFaceWest = 1u << 2;
constexpr uint8_t kFaceNorth = 1u << 3;

struct PromptGlyph {
    PromptGlyphKind kind = PromptGlyphKind::None;
    const char* text = "";
    uint8_t face_mask = 0;
};

const char* input_device_name(InputDevice device);
uint8_t gamepad_face_mask(const GamepadState& pad);
PromptGlyph prompt_for_action(std::string_view action, InputDevice device);

void draw_face_diamond(Canvas& canvas, Vec2 center, real_t size, uint8_t active_mask,
                       Color active_color, Color outline_color);

real_t measure_prompt_badge(std::string_view label, int scale);
void draw_prompt_badge(Canvas& canvas, Vec2 pos, std::string_view label, int scale,
                       Color text_color, Color border_color, Color fill_color);

real_t measure_prompt_glyph(const PromptGlyph& glyph, int scale);
void draw_prompt_glyph(Canvas& canvas, Vec2 pos, const PromptGlyph& glyph, int scale,
                       Color text_color, Color accent_color);

real_t measure_prompt_line(std::string_view prefix, const PromptGlyph& glyph,
                           std::string_view suffix, int scale);
void draw_prompt_line(Canvas& canvas, Vec2 pos, std::string_view prefix, const PromptGlyph& glyph,
                      std::string_view suffix, int scale, Color text_color, Color accent_color);
void draw_prompt_line_centered(Canvas& canvas, real_t viewport_width, real_t y,
                               std::string_view prefix, const PromptGlyph& glyph,
                               std::string_view suffix, int scale, Color text_color,
                               Color accent_color);

}  // namespace pocket

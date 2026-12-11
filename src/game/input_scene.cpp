// Node types for the input scene (scenes/input.scene), plus the game's
// type registration. The scene shows what pointer input reaches the game
// on a device. A pen, the mouse or a finger draws a trail whose dot size
// follows pressure and whose colour follows tilt; the eraser end clears
// it. A readout shows the pointer's kind, position, pressure, tilt and
// eraser state.

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "engine/input_prompts.h"
#include "engine/node2d.h"
#include "engine/scene_file.h"
#include "engine/scene_tree.h"
#include "game/scenes.h"

namespace pocket {

namespace {

constexpr Vec2 kExitButtonPos{592.0f, 32.0f};
constexpr Vec2 kExitButtonSize{120.0f, 30.0f};

bool in_exit_button(Vec2 pos) {
    return pos.x >= kExitButtonPos.x && pos.x <= kExitButtonPos.x + kExitButtonSize.x &&
           pos.y >= kExitButtonPos.y && pos.y <= kExitButtonPos.y + kExitButtonSize.y;
}

const char* kind_name(PointerKind kind) {
    switch (kind) {
        case PointerKind::Mouse: return "mouse";
        case PointerKind::Touch: return "touch";
        case PointerKind::Pen: return "pen";
        default: return "none";
    }
}

// No camera in this scene, so world coordinates are screen pixels.
class PenTrail : public Node2D {
public:
    PenTrail() : Node2D("PenTrail") {}

protected:
    void _process(double delta) override {
        (void)delta;
        const PointerState& p = get_tree()->input().pointer();
        if (!p.down) return;
        if (!p.eraser && in_exit_button(p.position)) return;
        if (p.eraser) {
            dots_.clear();
            return;
        }
        real_t radius = 1 + p.pressure * 10;
        // X tilt shifts red, Y tilt shifts blue.
        auto channel = [](real_t tilt) {
            return static_cast<uint8_t>(std::clamp(128 + tilt * 1.4f, 0.0f, 255.0f));
        };
        Color color{channel(p.tilt.x), 200, channel(p.tilt.y), 255};
        if (p.kind == PointerKind::Mouse) color = Color{140, 200, 255, 255};
        if (p.kind == PointerKind::Touch) color = Color{255, 200, 120, 255};
        if (dots_.size() < 4000) dots_.push_back({p.position, radius, color});
    }

    void _draw(Canvas& canvas) override {
        for (const auto& d : dots_) canvas.fill_circle(d.position, d.radius, d.color);
    }

private:
    struct Dot {
        Vec2 position;
        real_t radius;
        Color color;
    };
    std::vector<Dot> dots_;
};

class InputReadout : public Node {
public:
    InputReadout() : Node("InputReadout") {}

protected:
    void _ready() override {
        if (SceneTree* tree = get_tree()) {
            pointer_was_down_ = tree->input().pointer().down;
        }
    }

    void _physics_process(double delta) override {
        (void)delta;
        SceneTree* tree = get_tree();
        if (!tree) return;
        const PointerState& p = tree->input().pointer();
        const bool pointer_down = p.down;
        const bool pointer_tapped = pointer_down && !pointer_was_down_;
        pointer_was_down_ = pointer_down;
        if (pointer_tapped && in_exit_button(p.position)) {
            trigger_back(tree);
        }
    }

    void _draw(Canvas& canvas) override {
        const Input& input = get_tree()->input();
        const PointerState& p = input.pointer();
        const GamepadState& pad = input.gamepad();
        const InputDevice device = input.active_device();
        const bool to_menu = back_returns_to_menu(get_tree());

        const Color hint{150, 160, 180, 255};
        const Color text{220, 230, 240, 255};
        const Color accent{255, 230, 150, 255};
        const Color lit{120, 220, 140, 255};
        const Color dim_fill{32, 38, 52, 230};
        const Color dim_border{80, 92, 118, 255};

        canvas.draw_text({8, 8}, "pen, mouse or touch draws", hint, 2);
        {
            char active_buf[32];
            std::snprintf(active_buf, sizeof active_buf, "ACTIVE: %s", input_device_name(device));
            const std::string_view sv(active_buf);
            canvas.draw_text({712 - 16 * static_cast<real_t>(sv.size()), 8}, sv, accent, 2);
        }
        canvas.draw_text({8, 28},
                         to_menu ? "eraser clears; Esc/Select: menu" : "eraser clears; Esc/Select: quit",
                         hint, 2);
        const Color exit_border = to_menu ? Color{120, 235, 255, 255} : Color{255, 110, 96, 255};
        canvas.fill_rect(kExitButtonPos, kExitButtonSize, Color{30, 41, 59, 235});
        canvas.stroke_rect(kExitButtonPos, kExitButtonSize, exit_border);
        canvas.draw_text({kExitButtonPos.x + 28.0f, kExitButtonPos.y + 7.0f},
                         to_menu ? "MENU" : "QUIT", text, 2);
        char line[128];
        std::snprintf(line, sizeof line, "%-5s %s  x%5.1f y%5.1f", kind_name(p.kind),
                      p.down ? "down" : "up  ", static_cast<double>(p.position.x),
                      static_cast<double>(p.position.y));
        canvas.draw_text({8, 54}, line, text, 2);
        std::snprintf(line, sizeof line, "pressure %.3f  tilt %+5.1f %+5.1f  %s",
                      static_cast<double>(p.pressure), static_cast<double>(p.tilt.x),
                      static_cast<double>(p.tilt.y), p.eraser ? "ERASER" : "");
        canvas.draw_text({8, 74}, line, text, 2);
        canvas.fill_rect({8, 98}, {200, 8}, Color{60, 70, 90, 255});
        canvas.fill_rect({8, 98}, {200 * p.pressure, 8}, lit);

        // --- Gamepad panel ---
        canvas.fill_rect({8, 118}, {704, 330}, Color{14, 18, 28, 195});
        canvas.stroke_rect({8, 118}, {704, 330}, Color{55, 68, 92, 255});

        if (pad.connected) {
            std::string pad_label = pad.name.empty() ? std::string("connected") : pad.name;
            if (!pad.type.empty()) pad_label += " (" + pad.type + ")";
            if (pad_label.size() > 33) pad_label = pad_label.substr(0, 30) + "...";
            std::snprintf(line, sizeof line, "GAMEPAD: %s", pad_label.c_str());
            canvas.draw_text({18, 128}, line, text, 2);
        } else {
            canvas.draw_text({18, 128}, "GAMEPAD: none connected (press pad button)", hint, 2);
        }

        // Bumpers and triggers.
        auto draw_button_badge = [&](Vec2 pos, const char* label, GamepadButton btn) {
            const bool pressed = pad.is_pressed(btn);
            draw_prompt_badge(canvas, pos, label, 2, pressed ? Color{14, 18, 28, 255} : text,
                              pressed ? lit : dim_border, pressed ? lit : dim_fill);
        };
        draw_button_badge({18, 158}, "L", GamepadButton::LeftShoulder);
        canvas.draw_text({52, 160}, "LT", hint, 2);
        canvas.fill_rect({90, 162}, {130, 10}, Color{40, 44, 56, 255});
        canvas.fill_rect({90, 162}, {130 * std::clamp(pad.left_trigger, 0.0f, 1.0f), 10}, lit);
        std::snprintf(line, sizeof line, "%.2f", static_cast<double>(pad.left_trigger));
        canvas.draw_text({228, 160}, line, text, 2);

        canvas.draw_text({414, 160}, "RT", hint, 2);
        canvas.fill_rect({452, 162}, {130, 10}, Color{40, 44, 56, 255});
        canvas.fill_rect({452, 162}, {130 * std::clamp(pad.right_trigger, 0.0f, 1.0f), 10}, lit);
        std::snprintf(line, sizeof line, "%.2f", static_cast<double>(pad.right_trigger));
        canvas.draw_text({590, 160}, line, text, 2);
        draw_button_badge({672, 158}, "R", GamepadButton::RightShoulder);

        // D-pad cross.
        auto draw_dpad_dir = [&](Vec2 pos, GamepadButton btn) {
            const bool pressed = pad.is_pressed(btn);
            canvas.fill_rect(pos, {22, 22}, pressed ? lit : dim_fill);
            canvas.stroke_rect(pos, {22, 22}, pressed ? lit : dim_border);
        };
        draw_dpad_dir({65, 212}, GamepadButton::DpadUp);
        draw_dpad_dir({65, 256}, GamepadButton::DpadDown);
        draw_dpad_dir({43, 234}, GamepadButton::DpadLeft);
        draw_dpad_dir({87, 234}, GamepadButton::DpadRight);
        canvas.fill_rect({65, 234}, {22, 22}, dim_fill);
        canvas.draw_text({60, 288}, "DPAD", hint, 1);

        // Left & right analog sticks.
        auto draw_stick = [&](Vec2 center, Vec2 value, const char* label) {
            constexpr real_t kRadius = 26;
            canvas.fill_circle(center, kRadius, dim_fill);
            canvas.stroke_circle(center, kRadius, dim_border);
            canvas.draw_line({center.x - kRadius, center.y}, {center.x + kRadius, center.y},
                             Color{48, 56, 76, 255});
            canvas.draw_line({center.x, center.y - kRadius}, {center.x, center.y + kRadius},
                             Color{48, 56, 76, 255});
            Vec2 clamped{std::clamp(value.x, -1.0f, 1.0f), std::clamp(value.y, -1.0f, 1.0f)};
            const real_t len = clamped.length();
            if (len > 1.0f) clamped = clamped / len;
            const bool active = len > 0.35f;
            canvas.fill_circle(center + clamped * (kRadius - 6), 5, active ? lit : accent);
            canvas.draw_text({center.x - 28, center.y + 34}, label, hint, 1);
            std::snprintf(line, sizeof line, "%+.2f %+.2f", static_cast<double>(value.x),
                          static_cast<double>(value.y));
            canvas.draw_text({center.x - 44, center.y + 46}, line, text, 1);
        };
        draw_stick({186, 244}, pad.left_stick, "L STICK");
        draw_stick({296, 244}, pad.right_stick, "R STICK");

        // Back / Start center badges.
        draw_button_badge({386, 218}, "BACK", GamepadButton::Back);
        draw_button_badge({378, 254}, "START", GamepadButton::Start);

        // Face diamond (filled dots on pressed directions).
        const Vec2 diamond_center{596, 244};
        draw_face_diamond(canvas, diamond_center, 66, gamepad_face_mask(pad), lit, dim_border);
        canvas.draw_text({592, 198}, "N", hint, 1);
        canvas.draw_text({592, 282}, "S", hint, 1);
        canvas.draw_text({548, 240}, "W", hint, 1);
        canvas.draw_text({636, 240}, "E", hint, 1);

        // Live pressed positional button names and SDL3 reported labels (if available).
        struct ButtonTag {
            GamepadButton btn;
            const char* name;
        };
        constexpr ButtonTag kTags[] = {
            {GamepadButton::South, "SOUTH"},         {GamepadButton::East, "EAST"},
            {GamepadButton::West, "WEST"},           {GamepadButton::North, "NORTH"},
            {GamepadButton::LeftShoulder, "L"},      {GamepadButton::RightShoulder, "R"},
            {GamepadButton::Start, "START"},         {GamepadButton::Back, "BACK"},
            {GamepadButton::Guide, "GUIDE"},
            {GamepadButton::DpadUp, "DPAD_U"},       {GamepadButton::DpadDown, "DPAD_D"},
            {GamepadButton::DpadLeft, "DPAD_L"},     {GamepadButton::DpadRight, "DPAD_R"},
        };
        std::string held;
        for (const ButtonTag& tag : kTags) {
            if (!pad.is_pressed(tag.btn)) continue;
            if (!held.empty()) held += ' ';
            held += tag.name;
        }
        std::string held_line = held.empty() ? std::string("HELD: (none)") : ("HELD: " + held);
        if (held_line.size() > 42) held_line = held_line.substr(0, 39) + "...";
        canvas.draw_text({18, 314}, held_line, held.empty() ? hint : lit, 2);

        if (!pad.face_labels[0].empty() || !pad.face_labels[1].empty() ||
            !pad.face_labels[2].empty() || !pad.face_labels[3].empty()) {
            auto lbl = [](const std::string& s) { return s.empty() ? "?" : s.c_str(); };
            std::snprintf(line, sizeof line, "SDL3 LABELS: N=%s W=%s E=%s S=%s",
                          lbl(pad.face_labels[3]), lbl(pad.face_labels[2]),
                          lbl(pad.face_labels[1]), lbl(pad.face_labels[0]));
            const int label_scale = (std::string_view(line).size() > 42) ? 1 : 2;
            canvas.draw_text({18, 338}, line, text, label_scale);
        } else {
            canvas.draw_text({18, 338}, "LAYOUT: positional N/W/E/S diamond + L/R bumpers", hint, 1);
        }

        // Active prompt preview + sample gamepad glyph styles.
        canvas.draw_line({18, 364}, {702, 364}, Color{48, 56, 76, 255});
        const PromptGlyph restart_glyph = prompt_for_action("restart", device);
        const PromptGlyph fire_glyph = prompt_for_action("fire", device);
        draw_prompt_line(canvas, {18, 376}, "RESTART: ", restart_glyph, "", 2, hint, accent);
        draw_prompt_line(canvas, {372, 376}, "FIRE: ", fire_glyph, "", 2, hint, accent);

        canvas.draw_text({18, 414}, "PAD GLYPHS:", hint, 2);
        draw_prompt_glyph(canvas, {204, 414}, {PromptGlyphKind::FaceDiamond, "", kFaceSouth}, 2, text,
                          accent);
        draw_prompt_glyph(canvas, {236, 414}, {PromptGlyphKind::FaceDiamond, "", kFaceEast}, 2, text,
                          accent);
        draw_prompt_glyph(canvas, {268, 414}, {PromptGlyphKind::FaceDiamond, "", kFaceWest}, 2, text,
                          accent);
        draw_prompt_glyph(canvas, {300, 414}, {PromptGlyphKind::FaceDiamond, "", kFaceNorth}, 2, text,
                          accent);
        draw_prompt_glyph(canvas, {340, 414}, {PromptGlyphKind::Badge, "L", 0}, 2, text, accent);
        draw_prompt_glyph(canvas, {374, 414}, {PromptGlyphKind::Badge, "R", 0}, 2, text, accent);
        draw_prompt_glyph(canvas, {408, 414}, {PromptGlyphKind::Badge, "START", 0}, 2, text, accent);
    }

private:
    bool pointer_was_down_ = true;
};

}  // namespace

void register_input_types(NodeRegistry& registry) {
    registry.add<PenTrail>("PenTrail");
    registry.add<InputReadout>("InputReadout");
}

}  // namespace pocket

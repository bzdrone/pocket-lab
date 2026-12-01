// The input test scene: shows what pointer input reaches the game on a
// device. A pen, the mouse or a finger draws a trail whose dot size
// follows pressure and whose colour follows tilt; the eraser end clears
// it. A readout shows the pointer's kind, position, pressure, tilt and
// eraser state.

#include <algorithm>
#include <cstdio>
#include <vector>

#include "engine/camera_2d.h"
#include "engine/scene_tree.h"
#include "game/common.h"
#include "game/scenes.h"

namespace pocket {

namespace {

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
        if (p.eraser) {
            dots_.clear();
            return;
        }
        real_t radius = 0.5f + p.pressure * 5;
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
    void _draw(Canvas& canvas) override {
        const PointerState& p = get_tree()->input().pointer();
        Color hint{150, 160, 180, 255};
        Color text{220, 230, 240, 255};
        canvas.draw_text({4, 4}, "draw with pen, mouse or finger", hint);
        canvas.draw_text({4, 14}, "pen eraser clears; Esc quits", hint);
        char line[96];
        std::snprintf(line, sizeof line, "%-5s %s  x%5.1f y%5.1f", kind_name(p.kind),
                      p.down ? "down" : "up  ", static_cast<double>(p.position.x),
                      static_cast<double>(p.position.y));
        canvas.draw_text({4, 28}, line, text);
        std::snprintf(line, sizeof line, "pressure %.3f  tilt %+5.1f %+5.1f  %s",
                      static_cast<double>(p.pressure), static_cast<double>(p.tilt.x),
                      static_cast<double>(p.tilt.y), p.eraser ? "ERASER" : "");
        canvas.draw_text({4, 38}, line, text);
        canvas.fill_rect({4, 50}, {100, 4}, Color{60, 70, 90, 255});
        canvas.fill_rect({4, 50}, {100 * p.pressure, 4}, Color{120, 220, 140, 255});
    }
};

}  // namespace

std::unique_ptr<Node> make_input_scene() {
    auto scene = std::make_unique<Node>("Input");
    scene->add_child<PenTrail>();
    scene->add_child<CanvasLayer>()->add_child<InputReadout>();
    return scene;
}

std::unique_ptr<Node> make_scene(std::string_view name) {
    if (name == "side") return make_side_scene();
    if (name == "topdown") return make_topdown_scene();
    if (name == "input") return make_input_scene();
    return nullptr;
}

}  // namespace pocket

#include "platform/sdl3/platform_sdl3.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>
#include <string>

#include "engine/canvas.h"
#include "engine/scene_tree.h"

namespace pocket {

class Sdl3Canvas : public Canvas {
public:
    explicit Sdl3Canvas(SDL_Renderer* renderer) : renderer_(renderer) {}

    void fill_rect(Vec2 position, Vec2 size, Color color) override {
        set_color(color);
        SDL_FRect rect{position.x, position.y, size.x, size.y};
        SDL_RenderFillRect(renderer_, &rect);
    }

    void draw_line(Vec2 from, Vec2 to, Color color) override {
        set_color(color);
        SDL_RenderLine(renderer_, from.x, from.y, to.x, to.y);
    }

    void fill_circle(Vec2 center, real_t radius, Color color) override {
        set_color(color);
        if (radius < 0.5f) {
            SDL_RenderPoint(renderer_, center.x, center.y);
            return;
        }
        // One horizontal line per pixel row.
        for (real_t dy = -radius; dy <= radius; dy += 1) {
            real_t half = std::sqrt(std::max<real_t>(0, radius * radius - dy * dy));
            SDL_RenderLine(renderer_, center.x - half, center.y + dy, center.x + half,
                           center.y + dy);
        }
    }

    void draw_text(Vec2 position, std::string_view text, Color color) override {
        set_color(color);
        std::string s(text);  // SDL needs a terminated string
        SDL_RenderDebugText(renderer_, position.x, position.y, s.c_str());
    }

private:
    void set_color(Color c) {
        SDL_SetRenderDrawBlendMode(renderer_, c.a == 255 ? SDL_BLENDMODE_NONE : SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer_, c.r, c.g, c.b, c.a);
    }

    SDL_Renderer* renderer_;
};

Sdl3Platform::Sdl3Platform() = default;

Sdl3Platform::~Sdl3Platform() {
    canvas_.reset();
    if (renderer_) SDL_DestroyRenderer(renderer_);
    if (window_) SDL_DestroyWindow(window_);
    SDL_Quit();
}

bool Sdl3Platform::init(const char* title, int window_scale) {
    // Keep each input device's events separate: pens and fingers should
    // not also arrive as mouse events, or pens as touches.
    SDL_SetHint(SDL_HINT_PEN_MOUSE_EVENTS, "0");
    SDL_SetHint(SDL_HINT_PEN_TOUCH_EVENTS, "0");
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
    SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "0");

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return false;
    }
    if (!SDL_CreateWindowAndRenderer(title, kScreenWidth * window_scale,
                                     kScreenHeight * window_scale, SDL_WINDOW_RESIZABLE,
                                     &window_, &renderer_)) {
        std::fprintf(stderr, "SDL_CreateWindowAndRenderer failed: %s\n", SDL_GetError());
        return false;
    }
    SDL_SetRenderLogicalPresentation(renderer_, kScreenWidth, kScreenHeight,
                                     SDL_LOGICAL_PRESENTATION_INTEGER_SCALE);
    SDL_SetRenderVSync(renderer_, 1);
    canvas_ = std::make_unique<Sdl3Canvas>(renderer_);

    std::printf("SDL %d.%d.%d, video driver: %s, renderer: %s\n", SDL_MAJOR_VERSION,
                SDL_MINOR_VERSION, SDL_MICRO_VERSION, SDL_GetCurrentVideoDriver(),
                SDL_GetRendererName(renderer_));
    last_ticks_ns_ = SDL_GetTicksNS();
    return true;
}

namespace {

const char* action_for_key(SDL_Scancode code) {
    switch (code) {
        case SDL_SCANCODE_LEFT:
        case SDL_SCANCODE_A:
            return "move_left";
        case SDL_SCANCODE_RIGHT:
        case SDL_SCANCODE_D:
            return "move_right";
        case SDL_SCANCODE_SPACE:
        case SDL_SCANCODE_UP:
        case SDL_SCANCODE_W:
            return "jump";
        default:
            return nullptr;
    }
}

}  // namespace

void Sdl3Platform::handle_event(Input& input, SDL_Event& event) {
    // Mouse, touch and pen positions become game-screen pixels.
    SDL_ConvertEventToRenderCoordinates(renderer_, &event);
    PointerState& p = input.pointer();

    switch (event.type) {
        case SDL_EVENT_QUIT:
            quit_requested_ = true;
            break;

        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP:
            if (event.key.scancode == SDL_SCANCODE_ESCAPE && event.key.down) {
                quit_requested_ = true;
            } else if (const char* action = action_for_key(event.key.scancode)) {
                if (!event.key.repeat) input.set_action_strength(action, event.key.down ? 1 : 0);
            }
            break;

        case SDL_EVENT_MOUSE_MOTION:
            ++mouse_events_;
            if (p.kind == PointerKind::Pen || active_finger_ != 0) break;
            p.kind = PointerKind::Mouse;
            p.position = {event.motion.x, event.motion.y};
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
            ++mouse_events_;
            if (event.button.button != SDL_BUTTON_LEFT) break;
            p = PointerState{};
            p.kind = PointerKind::Mouse;
            p.position = {event.button.x, event.button.y};
            p.down = event.button.down;
            p.pressure = p.down ? 1 : 0;
            break;

        case SDL_EVENT_FINGER_DOWN:
            ++touch_events_;
            if (active_finger_ != 0) break;  // only the first finger drives the pointer
            active_finger_ = event.tfinger.fingerID;
            p = PointerState{};
            p.kind = PointerKind::Touch;
            p.down = true;
            p.pressure = 1;
            p.position = {event.tfinger.x, event.tfinger.y};
            break;
        case SDL_EVENT_FINGER_MOTION:
            ++touch_events_;
            if (event.tfinger.fingerID == active_finger_) {
                p.position = {event.tfinger.x, event.tfinger.y};
            }
            break;
        case SDL_EVENT_FINGER_UP:
        case SDL_EVENT_FINGER_CANCELED:
            ++touch_events_;
            if (event.tfinger.fingerID == active_finger_) {
                active_finger_ = 0;
                p.down = false;
                p.pressure = 0;
                p.position = {event.tfinger.x, event.tfinger.y};
            }
            break;

        case SDL_EVENT_PEN_PROXIMITY_IN:
            ++pen_events_;
            p = PointerState{};
            p.kind = PointerKind::Pen;
            break;
        case SDL_EVENT_PEN_PROXIMITY_OUT:
            ++pen_events_;
            p.down = false;
            p.pressure = 0;
            break;
        case SDL_EVENT_PEN_DOWN:
        case SDL_EVENT_PEN_UP:
            ++pen_events_;
            p.kind = PointerKind::Pen;
            p.down = event.ptouch.down;
            p.eraser = event.ptouch.eraser;
            p.position = {event.ptouch.x, event.ptouch.y};
            if (!p.down) p.pressure = 0;
            break;
        case SDL_EVENT_PEN_MOTION:
            ++pen_events_;
            p.kind = PointerKind::Pen;
            p.position = {event.pmotion.x, event.pmotion.y};
            p.eraser = (event.pmotion.pen_state & SDL_PEN_INPUT_ERASER_TIP) != 0;
            break;
        case SDL_EVENT_PEN_AXIS:
            ++pen_events_;
            p.kind = PointerKind::Pen;
            if (event.paxis.axis == SDL_PEN_AXIS_PRESSURE) p.pressure = event.paxis.value;
            if (event.paxis.axis == SDL_PEN_AXIS_XTILT) p.tilt.x = event.paxis.value;
            if (event.paxis.axis == SDL_PEN_AXIS_YTILT) p.tilt.y = event.paxis.value;
            break;

        default:
            break;
    }
}

bool Sdl3Platform::begin_frame(Input& input, double& elapsed) {
    SDL_Event event;
    while (SDL_PollEvent(&event)) handle_event(input, event);
    if (quit_requested_) return false;

    uint64_t now = SDL_GetTicksNS();
    elapsed = static_cast<double>(now - last_ticks_ns_) / 1e9;
    last_ticks_ns_ = now;
    // After a long stall (dragging the window, a breakpoint), don't try to
    // catch up more than a quarter of a second.
    elapsed = std::min(elapsed, 0.25);
    return true;
}

void Sdl3Platform::end_frame(SceneTree& tree) {
    SDL_SetRenderDrawColor(renderer_, 24, 26, 38, 255);
    SDL_RenderClear(renderer_);

    tree.draw(*canvas_);

    // Platform diagnostics along the bottom edge.
    char line[96];
    std::snprintf(line, sizeof line, "%s  pen:%u touch:%u mouse:%u",
                  SDL_GetCurrentVideoDriver(), pen_events_, touch_events_, mouse_events_);
    canvas_->draw_text({4, kScreenHeight - 10}, line, Color{120, 130, 150, 255});

    SDL_RenderPresent(renderer_);
}

}  // namespace pocket

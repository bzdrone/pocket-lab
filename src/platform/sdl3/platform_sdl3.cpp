#include "platform/sdl3/platform_sdl3.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "engine/canvas.h"
#include "engine/scene_tree.h"

namespace pocket {

class Sdl3Canvas : public Canvas {
public:
    Sdl3Canvas(SDL_Renderer* renderer, std::string res_root)
        : renderer_(renderer), res_root_(std::move(res_root)) {}

    ~Sdl3Canvas() override {
        for (auto& t : textures_) {
            if (t.texture) SDL_DestroyTexture(t.texture);
        }
    }

protected:
    void backend_fill_rect(Vec2 position, Vec2 size, Color color) override {
        set_color(color);
        SDL_FRect rect{position.x, position.y, size.x, size.y};
        SDL_RenderFillRect(renderer_, &rect);
    }

    void backend_line(Vec2 from, Vec2 to, Color color) override {
        set_color(color);
        SDL_RenderLine(renderer_, from.x, from.y, to.x, to.y);
    }

    void backend_fill_convex(const Vec2* points, int count, Color color) override {
        set_color(color);  // untextured geometry uses the draw blend mode
        SDL_FColor c{color.r / 255.0f, color.g / 255.0f, color.b / 255.0f, color.a / 255.0f};
        vertices_.clear();
        indices_.clear();
        for (int i = 0; i < count; ++i) {
            vertices_.push_back(SDL_Vertex{{points[i].x, points[i].y}, c, {0, 0}});
        }
        for (int i = 1; i + 1 < count; ++i) {  // triangle fan
            indices_.push_back(0);
            indices_.push_back(i);
            indices_.push_back(i + 1);
        }
        SDL_RenderGeometry(renderer_, nullptr, vertices_.data(), count, indices_.data(),
                           static_cast<int>(indices_.size()));
    }

    void backend_text(Vec2 position, std::string_view text, Color color, int scale) override {
        set_color(color);
        std::string s(text);  // SDL needs a terminated string
        // Enlarge with the render scale; positions are divided to match.
        float f = static_cast<float>(scale);
        SDL_SetRenderScale(renderer_, f, f);
        SDL_RenderDebugText(renderer_, position.x / f, position.y / f, s.c_str());
        SDL_SetRenderScale(renderer_, 1, 1);
    }

private:
    void set_color(Color c) {
        SDL_SetRenderDrawBlendMode(renderer_, c.a == 255 ? SDL_BLENDMODE_NONE : SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer_, c.r, c.g, c.b, c.a);
    }

    SDL_Renderer* renderer_;
    std::vector<SDL_Vertex> vertices_;
    std::vector<int> indices_;

    struct LoadedTexture {
        std::string path;
        SDL_Texture* texture;  // nullptr if loading failed (reported once)
        Vec2 size;
    };
    std::string res_root_;
    std::vector<LoadedTexture> textures_;

protected:
    int backend_texture(std::string_view path, Vec2* size) override {
        for (size_t i = 0; i < textures_.size(); ++i) {
            if (textures_[i].path == path) {
                *size = textures_[i].size;
                return textures_[i].texture ? static_cast<int>(i) : -1;
            }
        }
        std::string file(path);
        if (file.rfind("res://", 0) == 0) file = res_root_ + "/" + file.substr(6);
        SDL_Texture* texture = nullptr;
        Vec2 found{};
        if (SDL_Surface* surface = SDL_LoadPNG(file.c_str())) {
            texture = SDL_CreateTextureFromSurface(renderer_, surface);
            found = {static_cast<real_t>(surface->w), static_cast<real_t>(surface->h)};
            SDL_DestroySurface(surface);
        }
        if (!texture) std::fprintf(stderr, "can't load texture %s: %s\n", file.c_str(), SDL_GetError());
        textures_.push_back({std::string(path), texture, found});
        *size = found;
        return texture ? static_cast<int>(textures_.size() - 1) : -1;
    }

    void backend_draw_texture(int texture, Vec2 source, Vec2 source_size, const Vec2 corners[4],
                              Color modulate) override {
        const LoadedTexture& t = textures_[static_cast<size_t>(texture)];
        SDL_FColor c{modulate.r / 255.0f, modulate.g / 255.0f, modulate.b / 255.0f, modulate.a / 255.0f};
        float u0 = source.x / t.size.x, v0 = source.y / t.size.y;
        float u1 = (source.x + source_size.x) / t.size.x, v1 = (source.y + source_size.y) / t.size.y;
        SDL_Vertex v[4] = {{{corners[0].x, corners[0].y}, c, {u0, v0}},
                           {{corners[1].x, corners[1].y}, c, {u1, v0}},
                           {{corners[2].x, corners[2].y}, c, {u1, v1}},
                           {{corners[3].x, corners[3].y}, c, {u0, v1}}};
        const int quad[6] = {0, 1, 2, 0, 2, 3};
        SDL_RenderGeometry(renderer_, t.texture, v, 4, quad, 6);
    }
};

namespace {

void SDLCALL sdl3_audio_callback(void* userdata, SDL_AudioStream* stream, int additional_amount,
                                 int total_amount) {
    (void)total_amount;
    if (additional_amount <= 0) return;
    auto* mixer = static_cast<SoundMixer*>(userdata);
    size_t frames = static_cast<size_t>(additional_amount) / sizeof(float);
    float buf[512];
    while (frames > 0) {
        const size_t chunk = std::min(frames, sizeof(buf) / sizeof(buf[0]));
        mixer->mix(buf, chunk);
        SDL_PutAudioStreamData(stream, buf, static_cast<int>(chunk * sizeof(float)));
        frames -= chunk;
    }
}

}  // namespace

Sdl3Platform::Sdl3Platform() = default;

Sdl3Platform::~Sdl3Platform() {
    if (audio_stream_) {
        SDL_DestroyAudioStream(audio_stream_);
        audio_stream_ = nullptr;
    }
    for (SDL_Gamepad* pad : gamepads_) {
        if (pad) SDL_CloseGamepad(pad);
    }
    gamepads_.clear();
    canvas_.reset();
    if (renderer_) SDL_DestroyRenderer(renderer_);
    if (window_) SDL_DestroyWindow(window_);
    if (initialized_) SDL_Quit();
}

void Sdl3Platform::tile_window(WindowTile tile, int window_scale) {
    SDL_Rect usable{};
    WindowBorders borders;
    // Without border sizes the title bar may cover part of a neighbour.
    SDL_GetWindowBordersSize(window_, &borders.top, &borders.left, &borders.bottom, &borders.right);
    if (SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(window_), &usable)) {
        const WindowRect r = place_window({usable.x, usable.y, usable.w, usable.h}, tile, borders,
                                          kScreenWidth * window_scale, kScreenHeight * window_scale);
        if (SDL_SetWindowSize(window_, r.width, r.height) &&
            SDL_SetWindowPosition(window_, r.x, r.y)) return;
    }
    std::fprintf(stderr, "could not place the window: %s\n", SDL_GetError());
}

bool Sdl3Platform::init(const char* title, std::string res_root, int window_scale, WindowTile tile) {
    res_root_ = res_root;
    // Keep each input device's events separate: pens and fingers should
    // not also arrive as mouse events, or pens as touches.
    SDL_SetHint(SDL_HINT_PEN_MOUSE_EVENTS, "0");
    SDL_SetHint(SDL_HINT_PEN_TOUCH_EVENTS, "0");
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
    SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "0");

    const SDL_InitFlags subsystems = SDL_INIT_VIDEO | SDL_INIT_EVENTS |
                                     (replay_.playing() ? 0 : SDL_INIT_GAMEPAD);
    if (!SDL_Init(subsystems)) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return false;
    }
    initialized_ = true;
    title_ = title;
    SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE;
    if (tile.count) {
        is_tiled_ = true;
        title_ += " - window " + std::to_string(tile.number) + " of " + std::to_string(tile.count);
        flags |= SDL_WINDOW_HIDDEN;  // shown once it is in place
    }
    if (!SDL_CreateWindowAndRenderer(title_.c_str(), kScreenWidth * window_scale,
                                     kScreenHeight * window_scale, flags,
                                     &window_, &renderer_)) {
        std::fprintf(stderr, "SDL_CreateWindowAndRenderer failed: %s\n", SDL_GetError());
        return false;
    }
    if (tile.count) {
        tile_window(tile, window_scale);
        SDL_ShowWindow(window_);
    }
    SDL_SetRenderLogicalPresentation(renderer_, kScreenWidth, kScreenHeight,
                                     SDL_LOGICAL_PRESENTATION_LETTERBOX);
    SDL_SetRenderVSync(renderer_, 1);
    canvas_ = std::make_unique<Sdl3Canvas>(renderer_, std::move(res_root));

    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        std::fprintf(stderr, "audio disabled (SDL_InitSubSystem failed): %s\n", SDL_GetError());
    } else {
        const SDL_AudioSpec spec{SDL_AUDIO_F32, 1, SoundMixer::kSampleRate};
        audio_stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec,
                                                  sdl3_audio_callback, &mixer_);
        if (!audio_stream_ || !SDL_ResumeAudioStreamDevice(audio_stream_)) {
            std::fprintf(stderr, "audio disabled: %s\n", SDL_GetError());
            if (audio_stream_) {
                SDL_DestroyAudioStream(audio_stream_);
                audio_stream_ = nullptr;
            }
        }
    }

    std::printf("SDL %d.%d.%d, video driver: %s, renderer: %s\n", SDL_MAJOR_VERSION,
                SDL_MINOR_VERSION, SDL_MICRO_VERSION, SDL_GetCurrentVideoDriver(),
                SDL_GetRendererName(renderer_));
    last_ticks_ns_ = replay_.SDL_GetTicksNS();
    key_down_.assign(SDL_SCANCODE_COUNT, 0);
    return !replay_.get_error();
}

namespace {

struct KeyAction {
    SDL_Scancode key;
    const char* action;
};

// A key can drive several actions (Up is both "jump" and "move_up").
constexpr KeyAction kKeyActions[] = {
    {SDL_SCANCODE_LEFT, "move_left"},   {SDL_SCANCODE_A, "move_left"},
    {SDL_SCANCODE_RIGHT, "move_right"}, {SDL_SCANCODE_D, "move_right"},
    {SDL_SCANCODE_UP, "move_up"},       {SDL_SCANCODE_W, "move_up"},
    {SDL_SCANCODE_UP, "accelerate"},    {SDL_SCANCODE_W, "accelerate"},
    {SDL_SCANCODE_UP, "jump"},          {SDL_SCANCODE_W, "jump"},
    {SDL_SCANCODE_SPACE, "jump"},       {SDL_SCANCODE_DOWN, "move_down"},
    {SDL_SCANCODE_DOWN, "brake"},       {SDL_SCANCODE_S, "brake"},
    {SDL_SCANCODE_SPACE, "fire"},       {SDL_SCANCODE_Z, "fire"},
    {SDL_SCANCODE_J, "fire"},           {SDL_SCANCODE_SPACE, "handbrake"},
    {SDL_SCANCODE_LSHIFT, "handbrake"}, {SDL_SCANCODE_RSHIFT, "handbrake"},
    {SDL_SCANCODE_T, "switch_tyres"},   {SDL_SCANCODE_TAB, "switch_tyres"},
    {SDL_SCANCODE_N, "next_stage"},     {SDL_SCANCODE_R, "restart"},
    {SDL_SCANCODE_P, "pause"},          {SDL_SCANCODE_RETURN, "restart"},
    {SDL_SCANCODE_S, "move_down"},
    {SDL_SCANCODE_F1, "debug_collisions"},
    {SDL_SCANCODE_ESCAPE, "back"},     {SDL_SCANCODE_E, "interact"},
    {SDL_SCANCODE_B, "servers"},
    {SDL_SCANCODE_RETURN, "ui_accept"}, {SDL_SCANCODE_KP_ENTER, "ui_accept"},
    {SDL_SCANCODE_SPACE, "ui_accept"},  {SDL_SCANCODE_ESCAPE, "ui_cancel"},
};

struct ButtonAction {
    SDL_GamepadButton button;
    const char* action;
};

// Positional names, so the layout does not depend on the pad's labels:
// SOUTH is the bottom face button (A on an Xbox pad, B on a Nintendo one).
constexpr ButtonAction kButtonActions[] = {
    {SDL_GAMEPAD_BUTTON_DPAD_LEFT, "move_left"},
    {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, "move_right"},
    {SDL_GAMEPAD_BUTTON_DPAD_UP, "move_up"},
    {SDL_GAMEPAD_BUTTON_DPAD_UP, "jump"},
    {SDL_GAMEPAD_BUTTON_DPAD_DOWN, "move_down"},
    {SDL_GAMEPAD_BUTTON_SOUTH, "jump"},
    {SDL_GAMEPAD_BUTTON_SOUTH, "fire"},
    {SDL_GAMEPAD_BUTTON_SOUTH, "accelerate"},
    {SDL_GAMEPAD_BUTTON_EAST, "fire"},
    {SDL_GAMEPAD_BUTTON_EAST, "brake"},
    {SDL_GAMEPAD_BUTTON_WEST, "fire"},
    {SDL_GAMEPAD_BUTTON_WEST, "handbrake"},
    {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, "handbrake"},
    {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, "servers"},
    {SDL_GAMEPAD_BUTTON_NORTH, "next_stage"},
    {SDL_GAMEPAD_BUTTON_NORTH, "interact"},
    {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, "switch_tyres"},
    {SDL_GAMEPAD_BUTTON_START, "restart"},
    {SDL_GAMEPAD_BUTTON_START, "pause"},
    {SDL_GAMEPAD_BUTTON_SOUTH, "ui_accept"},
    {SDL_GAMEPAD_BUTTON_EAST, "ui_cancel"},
    {SDL_GAMEPAD_BUTTON_BACK, "ui_cancel"},
    {SDL_GAMEPAD_BUTTON_GUIDE, "ui_cancel"},
    {SDL_GAMEPAD_BUTTON_BACK, "back"},
    {SDL_GAMEPAD_BUTTON_GUIDE, "back"},
};

constexpr const char* kPlatformActions[] = {
    "move_left",    "move_right", "move_up",    "move_down",  "jump",
    "fire",         "accelerate", "brake",      "handbrake",  "switch_tyres",
    "next_stage",   "restart",    "pause",      "debug_collisions", "back", "interact", "servers",
    "ui_accept", "ui_cancel",
};

constexpr float kStickDeadzone = 0.35f;
constexpr float kTriggerDeadzone = 0.05f;

float stick_strength(float value, bool positive) {
    float v = positive ? value : -value;
    return v > kStickDeadzone ? 1.0f : 0.0f;
}

float trigger_strength(float value) {
    if (value <= kTriggerDeadzone) return 0.0f;
    return std::clamp((value - kTriggerDeadzone) / (1.0f - kTriggerDeadzone), 0.0f, 1.0f);
}

const char* sdl3_button_label_name(SDL_GamepadButtonLabel label) {
    switch (label) {
        case SDL_GAMEPAD_BUTTON_LABEL_A: return "A";
        case SDL_GAMEPAD_BUTTON_LABEL_B: return "B";
        case SDL_GAMEPAD_BUTTON_LABEL_X: return "X";
        case SDL_GAMEPAD_BUTTON_LABEL_Y: return "Y";
        case SDL_GAMEPAD_BUTTON_LABEL_CROSS: return "CROSS";
        case SDL_GAMEPAD_BUTTON_LABEL_CIRCLE: return "CIRCLE";
        case SDL_GAMEPAD_BUTTON_LABEL_SQUARE: return "SQUARE";
        case SDL_GAMEPAD_BUTTON_LABEL_TRIANGLE: return "TRIANGLE";
        default: return "";
    }
}

void sync_gamepad_info(Input& input, SDL_Gamepad* pad) {
    GamepadState& state = input.gamepad();
    state = GamepadState{};
    if (!pad) return;
    state.connected = true;
    if (const char* pad_name = SDL_GetGamepadName(pad)) state.name = pad_name;
    if (const char* pad_type = SDL_GetGamepadStringForType(SDL_GetGamepadType(pad))) {
        state.type = pad_type;
    }
    constexpr SDL_GamepadButton kFaceButtons[4] = {
        SDL_GAMEPAD_BUTTON_SOUTH,
        SDL_GAMEPAD_BUTTON_EAST,
        SDL_GAMEPAD_BUTTON_WEST,
        SDL_GAMEPAD_BUTTON_NORTH,
    };
    for (int i = 0; i < 4; ++i) {
        state.face_labels[i] = sdl3_button_label_name(SDL_GetGamepadButtonLabel(pad, kFaceButtons[i]));
    }
}

bool map_sdl3_button(Uint8 button, GamepadButton* out) {
    switch (button) {
        case SDL_GAMEPAD_BUTTON_SOUTH: *out = GamepadButton::South; return true;
        case SDL_GAMEPAD_BUTTON_EAST: *out = GamepadButton::East; return true;
        case SDL_GAMEPAD_BUTTON_WEST: *out = GamepadButton::West; return true;
        case SDL_GAMEPAD_BUTTON_NORTH: *out = GamepadButton::North; return true;
        case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: *out = GamepadButton::LeftShoulder; return true;
        case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: *out = GamepadButton::RightShoulder; return true;
        case SDL_GAMEPAD_BUTTON_START: *out = GamepadButton::Start; return true;
        case SDL_GAMEPAD_BUTTON_BACK: *out = GamepadButton::Back; return true;
        case SDL_GAMEPAD_BUTTON_DPAD_UP: *out = GamepadButton::DpadUp; return true;
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN: *out = GamepadButton::DpadDown; return true;
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT: *out = GamepadButton::DpadLeft; return true;
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: *out = GamepadButton::DpadRight; return true;
        case SDL_GAMEPAD_BUTTON_GUIDE: *out = GamepadButton::Guide; return true;
        default: return false;
    }
}

}  // namespace

void Sdl3Platform::handle_event(Input& input, SDL_Event& event) {
    // Mouse, touch and pen positions become game-screen pixels.
    if (renderer_) SDL_ConvertEventToRenderCoordinates(renderer_, &event);
    PointerState& p = input.pointer();

    switch (event.type) {
        case SDL_EVENT_QUIT:
            quit_requested_ = true;
            break;

        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP:
            if (event.key.down && !event.key.repeat) {
                input.set_active_device(InputDevice::KeyboardMouse);
            }
            if (!event.key.repeat) {
                const size_t sc = static_cast<size_t>(event.key.scancode);
                if (sc < key_down_.size()) {
                    key_down_[sc] = event.key.down ? 1 : 0;
                    sync_actions(input);
                }
            }
            break;

        case SDL_EVENT_WINDOW_FOCUS_LOST:
            std::fill(key_down_.begin(), key_down_.end(), 0);
            sync_actions(input);
            input.give_back_controls();
            break;

        case SDL_EVENT_GAMEPAD_ADDED:
            if (SDL_Gamepad* pad = SDL_OpenGamepad(event.gdevice.which)) {
                gamepads_.push_back(pad);
                std::printf("gamepad added: %s\n", SDL_GetGamepadName(pad));
                if (active_gamepad_id_ == 0) {
                    active_gamepad_id_ = SDL_GetGamepadID(pad);
                    sync_gamepad_info(input, pad);
                }
                if (startup_events_processed_) input.set_active_device(InputDevice::Gamepad);
            }
            break;
        case SDL_EVENT_GAMEPAD_REMOVED:
            if (SDL_Gamepad* pad = SDL_GetGamepadFromID(event.gdevice.which)) {
                auto it = std::find(gamepads_.begin(), gamepads_.end(), pad);
                if (it != gamepads_.end()) gamepads_.erase(it);
                SDL_CloseGamepad(pad);
                if (event.gdevice.which == active_gamepad_id_) {
                    if (!gamepads_.empty()) {
                        active_gamepad_id_ = SDL_GetGamepadID(gamepads_.front());
                        sync_gamepad_info(input, gamepads_.front());
                    } else {
                        active_gamepad_id_ = 0;
                        input.gamepad() = GamepadState{};
                        if (input.active_device() == InputDevice::Gamepad) {
                            input.set_active_device(InputDevice::KeyboardMouse);
                        }
                    }
                    sync_actions(input);
                }
            }
            break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        case SDL_EVENT_GAMEPAD_BUTTON_UP: {
            if (event.gbutton.which != active_gamepad_id_) {
                if (SDL_Gamepad* pad = SDL_GetGamepadFromID(event.gbutton.which)) {
                    active_gamepad_id_ = event.gbutton.which;
                    sync_gamepad_info(input, pad);
                }
            }
            GamepadButton gb{};
            if (map_sdl3_button(event.gbutton.button, &gb)) {
                input.gamepad().set_button(gb, event.gbutton.down);
            }
            if (event.gbutton.down) {
                input.set_active_device(InputDevice::Gamepad);
            }
            sync_actions(input);
            break;
        }
        case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
            if (event.gaxis.which != active_gamepad_id_) {
                if (SDL_Gamepad* pad = SDL_GetGamepadFromID(event.gaxis.which)) {
                    active_gamepad_id_ = event.gaxis.which;
                    sync_gamepad_info(input, pad);
                }
            }
            float v = std::clamp(static_cast<float>(event.gaxis.value) / 32767.0f, -1.0f, 1.0f);
            GamepadState& pad_state = input.gamepad();
            bool active_motion = false;
            switch (event.gaxis.axis) {
                case SDL_GAMEPAD_AXIS_LEFTX:
                    pad_state.left_stick.x = v;
                    active_motion = std::fabs(v) > kStickDeadzone;
                    break;
                case SDL_GAMEPAD_AXIS_LEFTY:
                    pad_state.left_stick.y = v;
                    active_motion = std::fabs(v) > kStickDeadzone;
                    break;
                case SDL_GAMEPAD_AXIS_RIGHTX:
                    pad_state.right_stick.x = v;
                    active_motion = std::fabs(v) > kStickDeadzone;
                    break;
                case SDL_GAMEPAD_AXIS_RIGHTY:
                    pad_state.right_stick.y = v;
                    active_motion = std::fabs(v) > kStickDeadzone;
                    break;
                case SDL_GAMEPAD_AXIS_LEFT_TRIGGER:
                    pad_state.left_trigger = std::max(0.0f, v);
                    active_motion = pad_state.left_trigger > 0.10f;
                    break;
                case SDL_GAMEPAD_AXIS_RIGHT_TRIGGER:
                    pad_state.right_trigger = std::max(0.0f, v);
                    active_motion = pad_state.right_trigger > 0.10f;
                    break;
                default:
                    break;
            }
            sync_actions(input);
            if (active_motion) {
                input.set_active_device(InputDevice::Gamepad);
            }
            break;
        }

        case SDL_EVENT_MOUSE_WHEEL:
            input.set_active_device(InputDevice::KeyboardMouse);
            input.add_scroll(event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? event.wheel.y : -event.wheel.y);
            break;
        case SDL_EVENT_MOUSE_MOTION:
            if (p.kind == PointerKind::Pen || active_finger_ != 0) break;
            p.kind = PointerKind::Mouse;
            p.position = {event.motion.x, event.motion.y};
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
            if (event.button.down) {
                input.set_active_device(InputDevice::KeyboardMouse);
            }
            if (event.button.button != SDL_BUTTON_LEFT) break;
            p = PointerState{};
            p.kind = PointerKind::Mouse;
            p.position = {event.button.x, event.button.y};
            p.down = event.button.down;
            p.pressure = p.down ? 1 : 0;
            break;

        case SDL_EVENT_FINGER_DOWN:
            input.set_active_device(InputDevice::Touch);
            if (active_finger_ != 0) break;  // only the first finger drives the pointer
            active_finger_ = event.tfinger.fingerID;
            p = PointerState{};
            p.kind = PointerKind::Touch;
            p.down = true;
            p.pressure = 1;
            p.position = {event.tfinger.x, event.tfinger.y};
            break;
        case SDL_EVENT_FINGER_MOTION:
            if (event.tfinger.fingerID == active_finger_) {
                p.position = {event.tfinger.x, event.tfinger.y};
            }
            break;
        case SDL_EVENT_FINGER_UP:
        case SDL_EVENT_FINGER_CANCELED:
            if (event.tfinger.fingerID == active_finger_) {
                active_finger_ = 0;
                p.cancelled = event.type == SDL_EVENT_FINGER_CANCELED;
                p.down = false;
                p.pressure = 0;
                p.position = {event.tfinger.x, event.tfinger.y};
            }
            break;

        case SDL_EVENT_PEN_PROXIMITY_IN:
            input.set_active_device(InputDevice::Pen);
            p = PointerState{};
            p.kind = PointerKind::Pen;
            break;
        case SDL_EVENT_PEN_PROXIMITY_OUT:
            p.cancelled = p.down;
            p.down = false;
            p.pressure = 0;
            break;
        case SDL_EVENT_PEN_DOWN:
        case SDL_EVENT_PEN_UP:
            if (event.ptouch.down) {
                input.set_active_device(InputDevice::Pen);
            }
            p.kind = PointerKind::Pen;
            p.cancelled = false;
            p.down = event.ptouch.down;
            p.eraser = event.ptouch.eraser;
            p.position = {event.ptouch.x, event.ptouch.y};
            if (!p.down) p.pressure = 0;
            break;
        case SDL_EVENT_PEN_MOTION:
            p.kind = PointerKind::Pen;
            p.position = {event.pmotion.x, event.pmotion.y};
            p.eraser = (event.pmotion.pen_state & SDL_PEN_INPUT_ERASER_TIP) != 0;
            break;
        case SDL_EVENT_PEN_AXIS:
            p.kind = PointerKind::Pen;
            if (event.paxis.axis == SDL_PEN_AXIS_PRESSURE) p.pressure = event.paxis.value;
            if (event.paxis.axis == SDL_PEN_AXIS_XTILT) p.tilt.x = event.paxis.value;
            if (event.paxis.axis == SDL_PEN_AXIS_YTILT) p.tilt.y = event.paxis.value;
            break;

        default:
            break;
    }
}

// Input reader only. The live platform retains the window and audio device.
bool Sdl3Platform::open_playback(const std::string& path) {
    if (!replay_.open_replay(path)) return false;
    key_down_.assign(SDL_SCANCODE_COUNT, 0);
    last_ticks_ns_ = replay_.SDL_GetTicksNS();
    return !replay_.get_error();
}

bool Sdl3Platform::start_capture(const std::string& path, double remainder, uint8_t scene) {
    start_controls_ = true;
    remainder_ = remainder;
    if (replay_.open_automatic(path, last_ticks_ns_, scene)) return true;
    replay_ = Sdl3Replay{};
    return false;
}

bool Sdl3Platform::finish_capture() {
    const bool ok = replay_.finish();
    replay_ = Sdl3Replay{};
    return ok;
}

// The title says who is playing. Of several tiled windows, only the one with
// the keyboard is heard.
void Sdl3Platform::update_window(const Input& input) {
    if (!window_) return;
    if (input.has_autopilot()) {
        const char* who = input.is_player_in_control() ? " - YOU" : " - BOT (press a control to take over)";
        if (who != title_suffix_) {
            title_suffix_ = who;
            SDL_SetWindowTitle(window_, (title_ + title_suffix_).c_str());
        }
    }
    const bool heard = !is_tiled_ || (SDL_GetWindowFlags(window_) & SDL_WINDOW_INPUT_FOCUS) != 0;
    if (audio_stream_ && heard != heard_) {
        heard_ = heard;
        SDL_SetAudioStreamGain(audio_stream_, heard ? 1.0f : 0.0f);
    }
}

bool Sdl3Platform::begin_frame(Input& input, double& elapsed) {
    if (start_controls_ && replay_.has_controls()) {
        start_controls_ = false;
        // A menu launch can leave controls held. Only keep keys bound to actions.
        auto keys = key_down_;
        std::fill(keys.begin(), keys.end(), 0);
        for (const auto& binding : kKeyActions) keys[binding.key] = key_down_[binding.key];
        replay_.sync_start(input, keys, remainder_);
        if (replay_.playing()) {
            key_down_ = std::move(keys);
            sync_actions(input);
            input.end_physics_tick();
        }
    }
    SDL_Event event;
    auto bound = [](SDL_Scancode key) {
        for (const auto& binding : kKeyActions) if (binding.key == key) return true;
        return false;
    };
    while (replay_.SDL_PollEvent(&event, bound)) {
        if (!replay_.automatic() && !replay_.uses_event(event.type)) continue;
        if (replay_.has_controls() && Sdl3Replay::pad_event(event.type)) {
            if (!replay_.playing()) handle_event(input, event);
            replay_.sync_pad(input);
            if (replay_.playing()) sync_actions(input);
        } else handle_event(input, event);
    }
    // SDL also sends device-added events for pads already present at launch.
    startup_events_processed_ = true;
    update_window(input);
    if (quit_requested_ || (replay_.get_error() && !replay_.automatic())) return false;

    const uint64_t now = replay_.SDL_GetTicksNS();
    if (replay_.get_error() && !replay_.automatic()) return false;
    elapsed = static_cast<double>(now - last_ticks_ns_) / 1e9;
    last_ticks_ns_ = now;
    // After a long stall (dragging the window, a breakpoint), don't try to
    // catch up more than a quarter of a second.
    elapsed = std::min(elapsed, 0.25);
    if (replay_.playing()) elapsed += remainder_;
    remainder_ = 0;
    return true;
}

void Sdl3Platform::sync_actions(Input& input) {
    constexpr size_t kActionCount = sizeof(kPlatformActions) / sizeof(kPlatformActions[0]);
    if (prev_action_strength_.size() != kActionCount) {
        prev_action_strength_.assign(kActionCount, 0.0f);
    }
    const GamepadState& pad = input.gamepad();
    for (size_t i = 0; i < kActionCount; ++i) {
        const std::string_view name = kPlatformActions[i];
        real_t strength = 0.0f;
        for (const KeyAction& k : kKeyActions) {
            const size_t sc = static_cast<size_t>(k.key);
            if (name == k.action && sc < key_down_.size() && key_down_[sc] != 0) {
                strength = 1.0f;
            }
        }
        if (pad.connected) {
            for (const ButtonAction& b : kButtonActions) {
                if (name != b.action) continue;
                GamepadButton gb{};
                if (map_sdl3_button(static_cast<Uint8>(b.button), &gb) && pad.is_pressed(gb)) {
                    strength = 1.0f;
                }
            }
            if (name == "move_left") {
                strength = std::max(strength, stick_strength(pad.left_stick.x, false));
            } else if (name == "move_right") {
                strength = std::max(strength, stick_strength(pad.left_stick.x, true));
            } else if (name == "move_up") {
                strength = std::max(strength, stick_strength(pad.left_stick.y, false));
            } else if (name == "move_down") {
                strength = std::max(strength, stick_strength(pad.left_stick.y, true));
            } else if (name == "accelerate") {
                strength = std::max(strength, trigger_strength(pad.right_trigger));
            } else if (name == "brake") {
                strength = std::max(strength, trigger_strength(pad.left_trigger));
            }
        }
        if (strength != prev_action_strength_[i]) {
            input.set_device_strength(name, strength);
            prev_action_strength_[i] = strength;
        }
    }
}

int Sdl3Platform::load_clip(std::string_view path) {
    int clip = mixer_.find_clip(path);
    if (clip >= 0) return clip;
    std::string file(path);
    if (file.rfind("res://", 0) == 0) file = res_root_ + "/" + file.substr(6);
    SDL_AudioSpec wav_spec{};
    Uint8* wav_buf = nullptr;
    Uint32 wav_len = 0;
    std::vector<float> samples;
    if (!SDL_LoadWAV(file.c_str(), &wav_spec, &wav_buf, &wav_len)) {
        std::fprintf(stderr, "can't load sound %s: %s\n", file.c_str(), SDL_GetError());
    } else {
        const SDL_AudioSpec dst_spec{SDL_AUDIO_F32, 1, SoundMixer::kSampleRate};
        Uint8* dst_buf = nullptr;
        int dst_len = 0;
        if (!SDL_ConvertAudioSamples(&wav_spec, wav_buf, static_cast<int>(wav_len), &dst_spec,
                                     &dst_buf, &dst_len)) {
            std::fprintf(stderr, "can't convert sound %s: %s\n", file.c_str(), SDL_GetError());
        } else if (dst_len > 0) {
            samples.resize(static_cast<size_t>(dst_len) / sizeof(float));
            std::memcpy(samples.data(), dst_buf, samples.size() * sizeof(float));
        }
        if (dst_buf) SDL_free(dst_buf);
        SDL_free(wav_buf);
    }
    return mixer_.add_clip(std::string(path), std::move(samples));
}

void Sdl3Platform::play_sound(std::string_view path, real_t gain) {
    if (!audio_stream_) return;
    mixer_.trigger(load_clip(path), static_cast<float>(gain));
}

void Sdl3Platform::apply_music(const MusicCommand& cmd) {
    if (cmd.kind == MusicCommand::Kind::Stop) {
        mixer_.stop_track(cmd.track, cmd.fade_ms);
        return;
    }
    if (!audio_stream_) return;
    mixer_.play_track(cmd.track, load_clip(cmd.path), static_cast<float>(cmd.gain), cmd.loop, cmd.fade_ms);
}

void Sdl3Platform::end_frame(SceneTree& tree) {
    for (const MusicCommand& cmd : tree.audio().take_pending_music()) {
        apply_music(cmd);
    }
    for (const SoundPlay& s : tree.audio().take_pending()) {
        play_sound(s.path, s.gain);
    }

    SDL_SetRenderDrawColor(renderer_, 24, 26, 38, 255);
    SDL_RenderClear(renderer_);

    tree.viewport_size = {static_cast<real_t>(kScreenWidth), static_cast<real_t>(kScreenHeight)};
    tree.draw(*canvas_);

    canvas_->set_transform({});

    if (viewing) {
        canvas_->fill_rect({0, 456}, {720, 24}, {16, 26, 40});
        canvas_->draw_text({18, 464}, "REPLAY", {120, 235, 255}, 1);
        canvas_->draw_text({463, 464}, "ESC / SELECT    [ STOP ]", {241, 236, 223}, 1);
    }
    ++frames_drawn_;
    if (!screenshot_path_.empty() && frames_drawn_ == screenshot_frame_) {
        SDL_Surface* shot = SDL_RenderReadPixels(renderer_, nullptr);
        if (!shot || !SDL_SavePNG(shot, screenshot_path_.c_str())) {
            std::fprintf(stderr, "screenshot failed: %s\n", SDL_GetError());
        } else {
            std::printf("saved %s\n", screenshot_path_.c_str());
        }
        if (shot) SDL_DestroySurface(shot);
        quit_requested_ = true;
    }
    SDL_RenderPresent(renderer_);
}

}  // namespace pocket

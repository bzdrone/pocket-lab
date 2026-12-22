#include "platform/sdl2/platform_sdl2.h"

#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <stb_image.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "engine/canvas.h"
#include "engine/scene_tree.h"

// SDL3's 8×8 debug font, so debug text looks the same as in SDL3 builds.
#include "platform/sdl2/SDL_render_debug_font.h"

namespace pocket {

namespace {

constexpr int kGlyphSize = 8;
constexpr int kGlyphsPerRow = 14;

// The atlas layout SDL3's SDL_RenderDebugText uses: each glyph padded by
// a pixel on every side, so scaling never bleeds in a neighbour.
SDL_Texture* create_font_atlas(SDL_Renderer* renderer) {
    const int rows = SDL_DEBUG_FONT_NUM_GLYPHS / kGlyphsPerRow + 1;
    SDL_Surface* atlas = SDL_CreateRGBSurfaceWithFormat(0, (kGlyphSize + 2) * kGlyphsPerRow,
                                                        rows * (kGlyphSize + 2), 32, SDL_PIXELFORMAT_RGBA32);
    if (!atlas) return nullptr;
    SDL_memset(atlas->pixels, 0, static_cast<size_t>(atlas->h * atlas->pitch));
    for (int glyph = 0; glyph < SDL_DEBUG_FONT_NUM_GLYPHS; ++glyph) {
        int column = glyph % kGlyphsPerRow, row = glyph / kGlyphsPerRow;
        auto* line = static_cast<Uint8*>(atlas->pixels) + (row * (kGlyphSize + 2) + 1) * atlas->pitch +
                     (column * (kGlyphSize + 2) + 1) * 4;
        const Uint8* bits = SDL_RenderDebugTextFontData + glyph * 8;
        for (int y = 0; y < kGlyphSize; ++y, line += atlas->pitch) {
            auto* pixel = reinterpret_cast<Uint32*>(line);
            for (int x = 0; x < kGlyphSize; ++x) pixel[x] = (bits[y] & (1 << x)) ? 0xffffffffu : 0u;
        }
    }
    SDL_Texture* texture = SDL_CreateTextureFromSurface(renderer, atlas);
    SDL_FreeSurface(atlas);
    if (texture) {
        SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(texture, SDL_ScaleModeNearest);
    }
    return texture;
}

// The atlas index of a character, or -1 for a blank one (SDL3's mapping).
int glyph_index(unsigned char c) {
    if (c <= 32 || (c >= 127 && c <= 160)) return -1;
    if (c < 127) return c - 33;
    int i = c - 67;
    return std::min(i, SDL_DEBUG_FONT_NUM_GLYPHS - 1);
}

SDL_Color to_sdl(Color c) { return SDL_Color{c.r, c.g, c.b, c.a}; }

}  // namespace

class Sdl2Canvas : public Canvas {
public:
    Sdl2Canvas(SDL_Renderer* renderer, std::string res_root)
        : renderer_(renderer), res_root_(std::move(res_root)) {}

    ~Sdl2Canvas() override {
        for (auto& t : textures_) {
            if (t.texture) SDL_DestroyTexture(t.texture);
        }
        if (font_) SDL_DestroyTexture(font_);
    }

protected:
    void backend_fill_rect(Vec2 position, Vec2 size, Color color) override {
        set_color(color);
        SDL_FRect rect{position.x, position.y, size.x, size.y};
        SDL_RenderFillRectF(renderer_, &rect);
    }

    void backend_line(Vec2 from, Vec2 to, Color color) override {
        set_color(color);
        SDL_RenderDrawLineF(renderer_, from.x, from.y, to.x, to.y);
    }

    void backend_fill_convex(const Vec2* points, int count, Color color) override {
        set_color(color);
        SDL_Color c = to_sdl(color);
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
        if (!font_) font_ = create_font_atlas(renderer_);
        if (!font_) return;
        SDL_SetTextureColorMod(font_, color.r, color.g, color.b);
        SDL_SetTextureAlphaMod(font_, color.a);
        float size = static_cast<float>(kGlyphSize * scale);
        float x = position.x;
        for (char ch : text) {
            int i = glyph_index(static_cast<unsigned char>(ch));
            if (i >= 0) {
                SDL_Rect src{(i % kGlyphsPerRow) * (kGlyphSize + 2) + 1, (i / kGlyphsPerRow) * (kGlyphSize + 2) + 1,
                             kGlyphSize, kGlyphSize};
                SDL_FRect dst{x, position.y, size, size};
                SDL_RenderCopyF(renderer_, font_, &src, &dst);
            }
            x += size;
        }
    }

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
        int w = 0, h = 0, channels = 0;
        if (stbi_uc* pixels = stbi_load(file.c_str(), &w, &h, &channels, 4)) {
            if (SDL_Surface* surface =
                    SDL_CreateRGBSurfaceWithFormatFrom(pixels, w, h, 32, w * 4, SDL_PIXELFORMAT_RGBA32)) {
                texture = SDL_CreateTextureFromSurface(renderer_, surface);
                SDL_FreeSurface(surface);
            }
            stbi_image_free(pixels);
            found = {static_cast<real_t>(w), static_cast<real_t>(h)};
        }
        if (!texture) {
            std::fprintf(stderr, "can't load texture %s: %s\n", file.c_str(),
                         w ? SDL_GetError() : stbi_failure_reason());
        }
        textures_.push_back({std::string(path), texture, found});
        *size = found;
        return texture ? static_cast<int>(textures_.size() - 1) : -1;
    }

    void backend_draw_texture(int texture, Vec2 source, Vec2 source_size, const Vec2 corners[4],
                              Color modulate) override {
        const LoadedTexture& t = textures_[static_cast<size_t>(texture)];
        SDL_Color c = to_sdl(modulate);
        float u0 = source.x / t.size.x, v0 = source.y / t.size.y;
        float u1 = (source.x + source_size.x) / t.size.x, v1 = (source.y + source_size.y) / t.size.y;
        SDL_Vertex v[4] = {{{corners[0].x, corners[0].y}, c, {u0, v0}},
                           {{corners[1].x, corners[1].y}, c, {u1, v0}},
                           {{corners[2].x, corners[2].y}, c, {u1, v1}},
                           {{corners[3].x, corners[3].y}, c, {u0, v1}}};
        const int quad[6] = {0, 1, 2, 0, 2, 3};
        SDL_RenderGeometry(renderer_, t.texture, v, 4, quad, 6);
    }

private:
    void set_color(Color c) {
        SDL_SetRenderDrawBlendMode(renderer_, c.a == 255 ? SDL_BLENDMODE_NONE : SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer_, c.r, c.g, c.b, c.a);
    }

    struct LoadedTexture {
        std::string path;
        SDL_Texture* texture;  // nullptr if loading failed (reported once)
        Vec2 size;
    };

    SDL_Renderer* renderer_;
    std::string res_root_;
    std::vector<LoadedTexture> textures_;
    std::vector<SDL_Vertex> vertices_;
    std::vector<int> indices_;
    SDL_Texture* font_ = nullptr;
};

namespace {

void SDLCALL sdl2_audio_callback(void* userdata, Uint8* stream, int len) {
    if (len <= 0) return;
    auto* mixer = static_cast<SoundMixer*>(userdata);
    mixer->mix(reinterpret_cast<float*>(stream), static_cast<size_t>(len) / sizeof(float));
}

}  // namespace

Sdl2Platform::Sdl2Platform() = default;

Sdl2Platform::~Sdl2Platform() {
    if (audio_device_ != 0) {
        SDL_CloseAudioDevice(audio_device_);
        audio_device_ = 0;
    }
    for (SDL_GameController* pad : controllers_) {
        if (pad) SDL_GameControllerClose(pad);
    }
    controllers_.clear();
    canvas_.reset();
    if (renderer_) SDL_DestroyRenderer(renderer_);
    if (window_) SDL_DestroyWindow(window_);
    SDL_Quit();
}

bool Sdl2Platform::init(const char* title, std::string res_root, int window_scale) {
    res_root_ = res_root;
    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS | SDL_INIT_GAMECONTROLLER) != 0) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return false;
    }
    if (SDL_CreateWindowAndRenderer(kScreenWidth * window_scale, kScreenHeight * window_scale,
                                    SDL_WINDOW_RESIZABLE, &window_, &renderer_) != 0) {
        std::fprintf(stderr, "SDL_CreateWindowAndRenderer failed: %s\n", SDL_GetError());
        return false;
    }
    SDL_SetWindowTitle(window_, title);
    SDL_RenderSetLogicalSize(renderer_, kScreenWidth, kScreenHeight);
    SDL_RenderSetVSync(renderer_, 1);
    canvas_ = std::make_unique<Sdl2Canvas>(renderer_, std::move(res_root));

    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
        std::fprintf(stderr, "audio disabled (SDL_InitSubSystem failed): %s\n", SDL_GetError());
    } else {
        SDL_AudioSpec want{};
        want.freq = SoundMixer::kSampleRate;
        want.format = AUDIO_F32SYS;
        want.channels = 1;
        want.samples = 1024;
        want.callback = sdl2_audio_callback;
        want.userdata = &mixer_;
        audio_device_ = SDL_OpenAudioDevice(nullptr, 0, &want, nullptr, 0);
        if (audio_device_ == 0) {
            std::fprintf(stderr, "audio disabled: %s\n", SDL_GetError());
        } else {
            SDL_PauseAudioDevice(audio_device_, 0);
        }
    }

    SDL_version linked;
    SDL_GetVersion(&linked);
    SDL_RendererInfo info{};
    SDL_GetRendererInfo(renderer_, &info);
    std::printf("SDL %d.%d.%d (built against %d.%d.%d), video driver: %s, renderer: %s%s\n", linked.major,
                linked.minor, linked.patch, SDL_MAJOR_VERSION, SDL_MINOR_VERSION, SDL_PATCHLEVEL,
                SDL_GetCurrentVideoDriver(), info.name,
                (info.flags & SDL_RENDERER_ACCELERATED) ? " (accelerated)" : " (software)");
    ticks_per_second_ = SDL_GetPerformanceFrequency();
    last_ticks_ = SDL_GetPerformanceCounter();
    key_down_.assign(SDL_NUM_SCANCODES, 0);
    return true;
}

namespace {

struct KeyAction {
    SDL_Scancode key;
    const char* action;
};

// The same keys as the SDL3 platform.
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
    SDL_GameControllerButton button;
    const char* action;
};

// SDL2 names face buttons by Xbox position: A is the bottom one, B the
// right, X the left. The same layout as the SDL3 platform.
constexpr ButtonAction kButtonActions[] = {
    {SDL_CONTROLLER_BUTTON_DPAD_LEFT, "move_left"},
    {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, "move_right"},
    {SDL_CONTROLLER_BUTTON_DPAD_UP, "move_up"},
    {SDL_CONTROLLER_BUTTON_DPAD_UP, "jump"},
    {SDL_CONTROLLER_BUTTON_DPAD_DOWN, "move_down"},
    {SDL_CONTROLLER_BUTTON_A, "jump"},
    {SDL_CONTROLLER_BUTTON_A, "fire"},
    {SDL_CONTROLLER_BUTTON_A, "accelerate"},
    {SDL_CONTROLLER_BUTTON_B, "fire"},
    {SDL_CONTROLLER_BUTTON_B, "brake"},
    {SDL_CONTROLLER_BUTTON_X, "fire"},
    {SDL_CONTROLLER_BUTTON_X, "handbrake"},
    {SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, "handbrake"},
    {SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, "servers"},
    {SDL_CONTROLLER_BUTTON_Y, "next_stage"},
    {SDL_CONTROLLER_BUTTON_Y, "interact"},
    {SDL_CONTROLLER_BUTTON_LEFTSHOULDER, "switch_tyres"},
    {SDL_CONTROLLER_BUTTON_START, "restart"},
    {SDL_CONTROLLER_BUTTON_START, "pause"},
    {SDL_CONTROLLER_BUTTON_A, "ui_accept"},
    {SDL_CONTROLLER_BUTTON_B, "ui_cancel"},
    {SDL_CONTROLLER_BUTTON_BACK, "ui_cancel"},
    {SDL_CONTROLLER_BUTTON_GUIDE, "ui_cancel"},
    {SDL_CONTROLLER_BUTTON_BACK, "back"},
    {SDL_CONTROLLER_BUTTON_GUIDE, "back"},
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

const char* sdl2_controller_type_name(SDL_GameControllerType type) {
    switch (type) {
        case SDL_CONTROLLER_TYPE_XBOX360: return "xbox360";
        case SDL_CONTROLLER_TYPE_XBOXONE: return "xboxone";
        case SDL_CONTROLLER_TYPE_PS3: return "ps3";
        case SDL_CONTROLLER_TYPE_PS4: return "ps4";
        case SDL_CONTROLLER_TYPE_PS5: return "ps5";
        case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO: return "switch";
        case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_PAIR: return "joycon";
        default: return "standard";
    }
}

void sync_controller_info(Input& input, SDL_GameController* pad) {
    GamepadState& state = input.gamepad();
    state = GamepadState{};
    if (!pad) return;
    state.connected = true;
    if (const char* pad_name = SDL_GameControllerName(pad)) state.name = pad_name;
    state.type = sdl2_controller_type_name(SDL_GameControllerGetType(pad));
}

bool map_sdl2_button(Uint8 button, GamepadButton* out) {
    switch (button) {
        case SDL_CONTROLLER_BUTTON_A: *out = GamepadButton::South; return true;
        case SDL_CONTROLLER_BUTTON_B: *out = GamepadButton::East; return true;
        case SDL_CONTROLLER_BUTTON_X: *out = GamepadButton::West; return true;
        case SDL_CONTROLLER_BUTTON_Y: *out = GamepadButton::North; return true;
        case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: *out = GamepadButton::LeftShoulder; return true;
        case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: *out = GamepadButton::RightShoulder; return true;
        case SDL_CONTROLLER_BUTTON_START: *out = GamepadButton::Start; return true;
        case SDL_CONTROLLER_BUTTON_BACK: *out = GamepadButton::Back; return true;
        case SDL_CONTROLLER_BUTTON_DPAD_UP: *out = GamepadButton::DpadUp; return true;
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN: *out = GamepadButton::DpadDown; return true;
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT: *out = GamepadButton::DpadLeft; return true;
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: *out = GamepadButton::DpadRight; return true;
        case SDL_CONTROLLER_BUTTON_GUIDE: *out = GamepadButton::Guide; return true;
        default: return false;
    }
}

}  // namespace

void Sdl2Platform::handle_event(Input& input, const SDL_Event& event) {
    switch (event.type) {
        case SDL_QUIT:
            quit_requested_ = true;
            break;

        case SDL_KEYDOWN:
        case SDL_KEYUP:
            if (event.type == SDL_KEYDOWN && !event.key.repeat) {
                input.set_active_device(InputDevice::KeyboardMouse);
            }
            if (!event.key.repeat) {
                const size_t sc = static_cast<size_t>(event.key.keysym.scancode);
                if (sc < key_down_.size()) {
                    key_down_[sc] = event.type == SDL_KEYDOWN ? 1 : 0;
                    sync_actions(input);
                }
            }
            break;

        case SDL_MOUSEWHEEL:
            input.set_active_device(InputDevice::KeyboardMouse);
            input.add_scroll(event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? event.wheel.preciseY
                                                                           : -event.wheel.preciseY);
            break;
        case SDL_WINDOWEVENT:
            if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
                std::fill(key_down_.begin(), key_down_.end(), 0);
                sync_actions(input);
                input.give_back_controls();
            }
            break;

        case SDL_JOYDEVICEADDED:
            // Report pads SDL can't map, which then give no input.
            if (!SDL_IsGameController(event.jdevice.which)) {
                std::printf("joystick without a gamepad mapping: %s\n",
                            SDL_JoystickNameForIndex(event.jdevice.which));
            }
            break;
        case SDL_CONTROLLERDEVICEADDED:
            if (SDL_GameController* pad = SDL_GameControllerOpen(event.cdevice.which)) {
                controllers_.push_back(pad);
                std::printf("gamepad added: %s\n", SDL_GameControllerName(pad));
                if (active_gamepad_id_ < 0) {
                    active_gamepad_id_ = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad));
                    sync_controller_info(input, pad);
                }
                if (startup_events_processed_) input.set_active_device(InputDevice::Gamepad);
            }
            break;
        case SDL_CONTROLLERDEVICEREMOVED:
            if (SDL_GameController* pad = SDL_GameControllerFromInstanceID(event.cdevice.which)) {
                auto it = std::find(controllers_.begin(), controllers_.end(), pad);
                if (it != controllers_.end()) controllers_.erase(it);
                SDL_GameControllerClose(pad);
                if (event.cdevice.which == active_gamepad_id_) {
                    if (!controllers_.empty()) {
                        SDL_GameController* next = controllers_.front();
                        active_gamepad_id_ = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(next));
                        sync_controller_info(input, next);
                    } else {
                        active_gamepad_id_ = -1;
                        input.gamepad() = GamepadState{};
                        if (input.active_device() == InputDevice::Gamepad) {
                            input.set_active_device(InputDevice::KeyboardMouse);
                        }
                    }
                    sync_actions(input);
                }
            }
            break;
        case SDL_CONTROLLERBUTTONDOWN:
        case SDL_CONTROLLERBUTTONUP: {
            if (event.cbutton.which != active_gamepad_id_) {
                if (SDL_GameController* pad = SDL_GameControllerFromInstanceID(event.cbutton.which)) {
                    active_gamepad_id_ = event.cbutton.which;
                    sync_controller_info(input, pad);
                }
            }
            bool down = event.type == SDL_CONTROLLERBUTTONDOWN;
            GamepadButton gb{};
            if (map_sdl2_button(event.cbutton.button, &gb)) {
                input.gamepad().set_button(gb, down);
            }
            if (down) {
                input.set_active_device(InputDevice::Gamepad);
            }
            sync_actions(input);
            break;
        }
        case SDL_CONTROLLERAXISMOTION: {
            if (event.caxis.which != active_gamepad_id_) {
                if (SDL_GameController* pad = SDL_GameControllerFromInstanceID(event.caxis.which)) {
                    active_gamepad_id_ = event.caxis.which;
                    sync_controller_info(input, pad);
                }
            }
            float value = std::clamp(static_cast<float>(event.caxis.value) / 32767.0f, -1.0f, 1.0f);
            GamepadState& pad_state = input.gamepad();
            bool active_motion = false;
            switch (event.caxis.axis) {
                case SDL_CONTROLLER_AXIS_LEFTX:
                    pad_state.left_stick.x = value;
                    active_motion = std::fabs(value) > kStickDeadzone;
                    break;
                case SDL_CONTROLLER_AXIS_LEFTY:
                    pad_state.left_stick.y = value;
                    active_motion = std::fabs(value) > kStickDeadzone;
                    break;
                case SDL_CONTROLLER_AXIS_RIGHTX:
                    pad_state.right_stick.x = value;
                    active_motion = std::fabs(value) > kStickDeadzone;
                    break;
                case SDL_CONTROLLER_AXIS_RIGHTY:
                    pad_state.right_stick.y = value;
                    active_motion = std::fabs(value) > kStickDeadzone;
                    break;
                case SDL_CONTROLLER_AXIS_TRIGGERLEFT:
                    pad_state.left_trigger = std::max(0.0f, value);
                    active_motion = pad_state.left_trigger > 0.10f;
                    break;
                case SDL_CONTROLLER_AXIS_TRIGGERRIGHT:
                    pad_state.right_trigger = std::max(0.0f, value);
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

        default:
            break;
    }
}

bool Sdl2Platform::begin_frame(Input& input, double& elapsed) {
    SDL_Event event;
    while (SDL_PollEvent(&event)) handle_event(input, event);
    // SDL also sends device-added events for pads already present at launch.
    startup_events_processed_ = true;
    if (quit_requested_) return false;

    uint64_t now = SDL_GetPerformanceCounter();
    elapsed = static_cast<double>(now - last_ticks_) / static_cast<double>(ticks_per_second_);
    last_ticks_ = now;
    // After a long stall, don't try to catch up more than a quarter of a second.
    elapsed = std::min(elapsed, 0.25);
    return true;
}

void Sdl2Platform::sync_actions(Input& input) {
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
                if (map_sdl2_button(static_cast<Uint8>(b.button), &gb) && pad.is_pressed(gb)) {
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

int Sdl2Platform::load_clip(std::string_view path) {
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
        SDL_AudioCVT cvt{};
        if (SDL_BuildAudioCVT(&cvt, wav_spec.format, wav_spec.channels, wav_spec.freq,
                              AUDIO_F32SYS, 1, SoundMixer::kSampleRate) < 0) {
            std::fprintf(stderr, "can't convert sound %s: %s\n", file.c_str(), SDL_GetError());
        } else if (cvt.needed != 0) {
            std::vector<Uint8> converted(static_cast<size_t>(wav_len) *
                                         static_cast<size_t>(cvt.len_mult));
            std::memcpy(converted.data(), wav_buf, wav_len);
            cvt.buf = converted.data();
            cvt.len = static_cast<int>(wav_len);
            if (SDL_ConvertAudio(&cvt) == 0 && cvt.len_cvt > 0) {
                samples.resize(static_cast<size_t>(cvt.len_cvt) / sizeof(float));
                std::memcpy(samples.data(), cvt.buf, samples.size() * sizeof(float));
            } else {
                std::fprintf(stderr, "can't convert sound %s: %s\n", file.c_str(), SDL_GetError());
            }
        } else if (wav_len > 0) {
            samples.resize(static_cast<size_t>(wav_len) / sizeof(float));
            std::memcpy(samples.data(), wav_buf, samples.size() * sizeof(float));
        }
        SDL_FreeWAV(wav_buf);
    }
    return mixer_.add_clip(std::string(path), std::move(samples));
}

void Sdl2Platform::play_sound(std::string_view path, real_t gain) {
    if (audio_device_ == 0) return;
    mixer_.trigger(load_clip(path), static_cast<float>(gain));
}

void Sdl2Platform::apply_music(const MusicCommand& cmd) {
    if (cmd.kind == MusicCommand::Kind::Stop) {
        mixer_.stop_track(cmd.track, cmd.fade_ms);
        return;
    }
    if (audio_device_ == 0) return;
    mixer_.play_track(cmd.track, load_clip(cmd.path), static_cast<float>(cmd.gain), cmd.loop, cmd.fade_ms);
}

void Sdl2Platform::end_frame(SceneTree& tree) {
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
    char line[64];
    std::snprintf(line, sizeof line, "%s", SDL_GetCurrentVideoDriver());
    canvas_->draw_text({8, kScreenHeight - 20}, line, Color{120, 130, 150, 255}, 2);

    ++frames_drawn_;
    if (!screenshot_path_.empty() && frames_drawn_ == screenshot_frame_) {
        int w = 0, h = 0;
        SDL_GetRendererOutputSize(renderer_, &w, &h);
        SDL_Surface* shot = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ARGB8888);
        if (!shot || SDL_RenderReadPixels(renderer_, nullptr, SDL_PIXELFORMAT_ARGB8888, shot->pixels, shot->pitch) != 0 ||
            SDL_SaveBMP(shot, screenshot_path_.c_str()) != 0) {
            std::fprintf(stderr, "screenshot failed: %s\n", SDL_GetError());
        } else {
            std::printf("saved %s\n", screenshot_path_.c_str());
        }
        if (shot) SDL_FreeSurface(shot);
        quit_requested_ = true;
    }
    SDL_RenderPresent(renderer_);
}

}  // namespace pocket

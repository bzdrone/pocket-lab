// The top-down test scene: a fixed camera over a grid of town blocks,
// and a tank that turns and drives along the roads collecting pickups.
// No gravity: the tank's body floats.
//
// Keyboard: left/right turn, up/down drive. Pointer (mouse, pen or
// touch held down): the tank turns towards it and drives there.

#include <algorithm>
#include <cmath>

#include "engine/camera_2d.h"
#include "engine/physics/character_body_2d.h"
#include "engine/scene_tree.h"
#include "game/common.h"
#include "game/scenes.h"

namespace pocket {

namespace {

constexpr real_t kPi = 3.14159265f;

class TopDownScene : public Node {
public:
    TopDownScene() : Node("TopDown") {}
    GameState state;
};

class Tank : public CharacterBody2D {
public:
    Tank() : CharacterBody2D("Player") {}

    static constexpr real_t kSpeed = 70;
    static constexpr real_t kTurnSpeed = 3;  // rad/s

protected:
    void _ready() override {
        add_to_group("players");
        motion_mode = MotionMode::Floating;
        collision_layer = kLayerPlayer;
        collision_mask = kLayerWorld;
        position = {180, 224};
        rotation = -kPi / 2;  // facing up
        add_child<CollisionShape2D>(Shape2D::circle(7));
    }

    void _physics_process(double delta) override {
        const real_t dt = static_cast<real_t>(delta);
        SceneTree* tree = get_tree();
        const Input& input = tree->input();
        const PointerState& p = input.pointer();

        real_t turn = input.get_axis("move_left", "move_right");
        real_t drive = input.get_axis("move_down", "move_up");
        if (p.down) {
            // Steer towards the pointer and drive while it's ahead.
            Vec2 to = tree->screen_to_world(p.position) - position;
            if (to.length() > 6) {
                real_t want = std::atan2(to.y, to.x);
                real_t diff = std::remainder(want - rotation, 2 * kPi);
                turn = std::clamp(diff * 4, -1.0f, 1.0f);
                drive = std::cos(diff) > 0.7f ? 1.0f : 0.0f;
            }
        }
        rotation += turn * kTurnSpeed * dt;
        velocity = Vec2{std::cos(rotation), std::sin(rotation)} * (drive * kSpeed);
        move_and_slide();
    }

    void _draw(Canvas& canvas) override {
        // Local coordinates: the tank faces +x; rotation turns the drawing.
        canvas.fill_rect({-8, -7}, {16, 3}, Color{40, 50, 40, 255});  // tracks
        canvas.fill_rect({-8, 4}, {16, 3}, Color{40, 50, 40, 255});
        canvas.fill_rect({-7, -4}, {14, 8}, Color{90, 150, 90, 255});  // hull
        canvas.fill_rect({0, -1}, {11, 2}, Color{50, 70, 50, 255});    // barrel
        canvas.fill_circle({0, 0}, 3.5f, Color{120, 190, 120, 255});   // turret
    }
};

class Streets : public Node2D {
public:
    Streets() : Node2D("Streets") {}

protected:
    void _draw(Canvas& canvas) override {
        canvas.fill_rect({0, 0}, {360, 240}, Color{70, 72, 80, 255});
        // Fountain in the plaza where a block is missing.
        canvas.fill_circle({220, 120}, 12, Color{90, 110, 150, 255});
        canvas.fill_circle({220, 120}, 6, Color{150, 190, 230, 255});
    }
};

}  // namespace

std::unique_ptr<Node> make_topdown_scene() {
    auto scene = std::make_unique<TopDownScene>();
    GameState* state = &scene->state;

    scene->add_child<Streets>();
    auto* camera = scene->add_child<Camera2D>();  // fixed over the town
    camera->position = {180, 120};

    Color wall{30, 32, 40, 255};
    scene->add_child<Block>("North", Vec2{180, -4}, Vec2{360, 8}, wall);
    scene->add_child<Block>("South", Vec2{180, 244}, Vec2{360, 8}, wall);
    scene->add_child<Block>("West", Vec2{-4, 120}, Vec2{8, 240}, wall);
    scene->add_child<Block>("East", Vec2{364, 120}, Vec2{8, 240}, wall);

    Color roof{150, 95, 75, 255};
    const real_t xs[] = {60, 140, 220, 300};
    const real_t ys[] = {50, 120, 190};
    for (real_t y : ys) {
        for (real_t x : xs) {
            if (x == 220 && y == 120) continue;  // the plaza
            scene->add_child<Block>("TownBlock", Vec2{x, y}, Vec2{44, 36}, roof);
        }
    }

    scene->add_child<Pickup>(Vec2{100, 85}, state);
    scene->add_child<Pickup>(Vec2{260, 85}, state);
    scene->add_child<Pickup>(Vec2{100, 155}, state);
    scene->add_child<Pickup>(Vec2{260, 155}, state);
    scene->add_child<Pickup>(Vec2{180, 50}, state);

    scene->add_child<Tank>();

    auto* hud_layer = scene->add_child<CanvasLayer>();
    hud_layer->add_child<Hud>(state, "F1 SHAPES");
    return scene;
}

}  // namespace pocket

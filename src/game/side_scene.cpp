// The side-on test scene: a yard wider than the screen, with a low roof
// and a high roof (both jump-through), a fence too tall to jump from the
// ground, a patroller on the high roof, and pickups. The camera follows
// the player.

#include <algorithm>

#include "engine/camera_2d.h"
#include "engine/physics/area_2d.h"
#include "engine/physics/character_body_2d.h"
#include "engine/scene_tree.h"
#include "game/common.h"
#include "game/scenes.h"

namespace pocket {

namespace {

constexpr real_t kLevelWidth = 1440;
constexpr real_t kLevelHeight = 480;
// Twice Godot's default: the scene was tuned at half this scale, and
// doubling distances and accelerations together keeps the same timing.
const Vec2 kGravity{0, 1960};
const Vec2 kStart{80, 400};

class SideScene : public Node {
public:
    SideScene() : Node("Side") {}
    GameState state;

protected:
    void _ready() override { get_tree()->physics_space().default_gravity = kGravity; }
};

class Runner : public CharacterBody2D {
public:
    explicit Runner(GameState* state) : CharacterBody2D("Player"), state_(state) {}

    static constexpr real_t kSpeed = 240;
    static constexpr real_t kJumpSpeed = 760;  // about 147 px high

    Signal<> jumped;
    Signal<> landed;

    void hurt() {
        if (state_->lives > 1) {
            --state_->lives;
        } else {
            *state_ = GameState{};  // game over: start again
        }
        position = kStart;
        velocity = {};
    }

protected:
    void _ready() override {
        add_to_group("players");
        position = kStart;
        collision_layer = kLayerPlayer;
        collision_mask = kLayerWorld;
        add_child<CollisionShape2D>(Shape2D::rectangle({20, 28}));
        auto* camera = add_child<Camera2D>();
        camera->limit_left = 0;
        camera->limit_top = 0;
        camera->limit_right = kLevelWidth;
        camera->limit_bottom = kLevelHeight;
    }

    void _physics_process(double delta) override {
        const Input& input = get_tree()->input();
        const real_t dt = static_cast<real_t>(delta);
        bool was_on_floor = is_on_floor();

        velocity += get_gravity() * dt;
        velocity.x = input.get_axis("move_left", "move_right") * kSpeed;
        if (velocity.x != 0) facing_ = velocity.x < 0 ? -1 : 1;
        if (is_on_floor() && input.is_action_just_pressed("jump")) {
            velocity.y = -kJumpSpeed;
            jumped.emit();
        }
        move_and_slide();
        if (is_on_floor() && !was_on_floor) landed.emit();
    }

    void _draw(Canvas& canvas) override {
        canvas.fill_rect({-10, -14}, {20, 28}, Color{240, 180, 60, 255});
        canvas.fill_rect({facing_ < 0 ? -8.0f : 2.0f, -8}, {6, 6}, Color{30, 30, 40, 255});
    }

private:
    GameState* state_;
    real_t facing_ = 1;
};

// Walks back and forth between two x positions, under gravity. Its
// hitbox hurts the player.
class Patroller : public CharacterBody2D {
public:
    Patroller(Vec2 start, real_t min_x, real_t max_x)
        : CharacterBody2D("Patroller"), min_x_(min_x), max_x_(max_x) {
        position = start;
    }

protected:
    void _ready() override {
        collision_layer = kLayerEnemy;
        collision_mask = kLayerWorld;
        add_child<CollisionShape2D>(Shape2D::rectangle({28, 20}));
        auto* hitbox = add_child<Area2D>("Hitbox");
        hitbox->collision_layer = 0;
        hitbox->collision_mask = kLayerPlayer;
        hitbox->add_child<CollisionShape2D>(Shape2D::rectangle({24, 16}));
        hitbox->body_entered.connect([](Node2D* body) {
            if (body->is_in_group("players")) static_cast<Runner*>(body)->hurt();
        });
    }

    void _physics_process(double delta) override {
        velocity += get_gravity() * static_cast<real_t>(delta);
        if (position.x <= min_x_) direction_ = 1;
        if (position.x >= max_x_) direction_ = -1;
        velocity.x = direction_ * 60;
        move_and_slide();
    }

    void _draw(Canvas& canvas) override {
        canvas.fill_rect({-14, -10}, {28, 20}, Color{230, 230, 220, 255});
        canvas.fill_rect({direction_ < 0 ? -18.0f : 10.0f, -6}, {8, 4}, Color{240, 150, 40, 255});
        canvas.fill_rect({direction_ < 0 ? -10.0f : 4.0f, -6}, {4, 4}, Color{20, 20, 30, 255});
    }

private:
    real_t min_x_;
    real_t max_x_;
    real_t direction_ = 1;
};

// Background shapes with no collision: sky bands, the shed and garage
// walls under their roofs, the leaf pile.
class Backdrop : public Node2D {
public:
    Backdrop() : Node2D("Backdrop") {}

protected:
    void _draw(Canvas& canvas) override {
        canvas.fill_rect({0, 0}, {kLevelWidth, 160}, Color{60, 70, 110, 255});
        canvas.fill_rect({0, 160}, {kLevelWidth, 140}, Color{80, 90, 130, 255});
        canvas.fill_rect({0, 300}, {kLevelWidth, 140}, Color{100, 105, 140, 255});
        canvas.fill_rect({300, 344}, {200, 96}, Color{120, 80, 60, 255});   // shed
        canvas.fill_rect({670, 256}, {260, 184}, Color{90, 100, 110, 255});  // garage
        canvas.fill_rect({780, 350}, {60, 90}, Color{60, 66, 74, 255});      // garage door
        Vec2 pile[5] = {{1240, 440}, {1280, 408}, {1330, 396}, {1380, 412}, {1410, 440}};
        canvas.fill_polygon(pile, 5, Color{180, 110, 40, 255});
    }
};

}  // namespace

std::unique_ptr<Node> make_side_scene() {
    auto scene = std::make_unique<SideScene>();
    GameState* state = &scene->state;

    scene->add_child<Backdrop>();
    Color ground{70, 90, 60, 255};
    Color wall{40, 44, 60, 255};
    Color roof{60, 130, 130, 255};
    scene->add_child<Block>("Ground", Vec2{kLevelWidth / 2, 460}, Vec2{kLevelWidth, 40}, ground);
    scene->add_child<Block>("LeftWall", Vec2{-16, 240}, Vec2{32, 480}, wall);
    scene->add_child<Block>("RightWall", Vec2{kLevelWidth + 16, 240}, Vec2{32, 480}, wall);
    scene->add_child<Block>("ShedRoof", Vec2{400, 344}, Vec2{220, 12}, roof, true);
    scene->add_child<Block>("GarageRoof", Vec2{800, 256}, Vec2{280, 12}, roof, true);
    scene->add_child<Block>("Fence", Vec2{1120, 350}, Vec2{16, 180}, Color{170, 90, 50, 255});

    scene->add_child<Pickup>(Vec2{360, 310}, state);
    scene->add_child<Pickup>(Vec2{600, 410}, state);
    scene->add_child<Pickup>(Vec2{840, 220}, state);
    scene->add_child<Pickup>(Vec2{1320, 380}, state, 50);

    // Before the player, so touch sets the actions before it reads them;
    // in a CanvasLayer, so its touch zones draw in screen space.
    scene->add_child<CanvasLayer>()->add_child<TouchControls>();
    scene->add_child<Patroller>(Vec2{720, 220}, 690, 910);
    scene->add_child<Runner>(state);

    auto* hud_layer = scene->add_child<CanvasLayer>();
    hud_layer->add_child<Hud>(state, "F1 SHAPES");
    return scene;
}

}  // namespace pocket

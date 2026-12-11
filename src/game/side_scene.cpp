// Node types for the side-on scene (scenes/side.scene): the runner, the
// patroller and the background.

#include "engine/physics/area_2d.h"
#include "engine/physics/character_body_2d.h"
#include "engine/scene_file.h"
#include "engine/scene_tree.h"
#include "engine/value.h"
#include "game/common.h"
#include "game/scenes.h"

namespace pocket {

namespace {

// The player. Give it a CollisionShape2D child and, to follow it, a
// Camera2D child. Properties: speed, jump_speed.
class Runner : public CharacterBody2D {
public:
    Runner() : CharacterBody2D("Runner") {
        collision_layer = kLayerPlayer;
        collision_mask = kLayerWorld;
    }

    real_t speed = 240;
    real_t jump_speed = 760;

    Signal<> jumped;
    Signal<> landed;

    void hurt() {
        if (!match_playing(get_tree())) return;
        if (Lives* lives = find_lives(get_tree())) lives->lose_life();
        position = start_;
        velocity = {};
    }

protected:
    void _ready() override {
        add_to_group("players");
        start_ = position;
    }

    bool _set(std::string_view key, const Value& value) override {
        if (key == "speed") return value.get(&speed);
        if (key == "jump_speed") return value.get(&jump_speed);
        return CharacterBody2D::_set(key, value);
    }

    void _physics_process(double delta) override {
        if (!match_playing(get_tree())) return;
        const Input& input = get_tree()->input();
        const real_t dt = static_cast<real_t>(delta);
        bool was_on_floor = is_on_floor();

        velocity += get_gravity() * dt;
        velocity.x = input.get_axis("move_left", "move_right") * speed;
        if (velocity.x != 0) facing_ = velocity.x < 0 ? -1 : 1;
        if (is_on_floor() && input.is_action_just_pressed("jump")) {
            velocity.y = -jump_speed;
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
    Vec2 start_{};
    real_t facing_ = 1;
};

// Walks back and forth between min_x and max_x, under gravity. A child
// Area2D named "Hitbox" hurts players it touches. Properties: min_x,
// max_x, speed.
class Patroller : public CharacterBody2D {
public:
    Patroller() : CharacterBody2D("Patroller") {
        collision_layer = kLayerEnemy;
        collision_mask = kLayerWorld;
    }

protected:
    void _ready() override {
        Node* hitbox = get_node("Hitbox");
        CollisionObject2D* object = hitbox ? hitbox->as_collision_object() : nullptr;
        if (object && object->kind() == CollisionObject2D::Kind::Area) {
            static_cast<Area2D*>(object)->body_entered.connect([](Node2D* body) {
                if (body->is_in_group("players")) static_cast<Runner*>(body)->hurt();
            });
        }
    }

    bool _set(std::string_view key, const Value& value) override {
        if (key == "min_x") return value.get(&min_x_);
        if (key == "max_x") return value.get(&max_x_);
        if (key == "speed") return value.get(&speed_);
        return CharacterBody2D::_set(key, value);
    }

    void _physics_process(double delta) override {
        if (!match_playing(get_tree())) return;
        velocity += get_gravity() * static_cast<real_t>(delta);
        if (position.x <= min_x_) direction_ = 1;
        if (position.x >= max_x_) direction_ = -1;
        velocity.x = direction_ * speed_;
        move_and_slide();
    }

    void _draw(Canvas& canvas) override {
        canvas.fill_rect({-14, -10}, {28, 20}, Color{230, 230, 220, 255});
        canvas.fill_rect({direction_ < 0 ? -18.0f : 10.0f, -6}, {8, 4}, Color{240, 150, 40, 255});
        canvas.fill_rect({direction_ < 0 ? -10.0f : 4.0f, -6}, {4, 4}, Color{20, 20, 30, 255});
    }

private:
    real_t min_x_ = 0;
    real_t max_x_ = 0;
    real_t speed_ = 60;
    real_t direction_ = 1;
};

// Background shapes with no collision: sky bands, the shed and garage
// walls under their roofs, the leaf pile. Drawn for a 1440×480 yard.
class Backdrop : public Node2D {
public:
    Backdrop() : Node2D("Backdrop") {}

protected:
    void _draw(Canvas& canvas) override {
        constexpr real_t width = 1440;
        canvas.fill_rect({0, 0}, {width, 160}, Color{60, 70, 110, 255});
        canvas.fill_rect({0, 160}, {width, 140}, Color{80, 90, 130, 255});
        canvas.fill_rect({0, 300}, {width, 140}, Color{100, 105, 140, 255});
        canvas.fill_rect({300, 344}, {200, 96}, Color{120, 80, 60, 255});   // shed
        canvas.fill_rect({670, 256}, {260, 184}, Color{90, 100, 110, 255});  // garage
        canvas.fill_rect({780, 350}, {60, 90}, Color{60, 66, 74, 255});      // garage door
        Vec2 pile[5] = {{1240, 440}, {1280, 408}, {1330, 396}, {1380, 412}, {1410, 440}};
        canvas.fill_polygon(pile, 5, Color{180, 110, 40, 255});
    }
};

}  // namespace

void register_side_types(NodeRegistry& registry) {
    registry.add<Runner>("Runner");
    registry.add<Patroller>("Patroller");
    registry.add<Backdrop>("Backdrop");
}

}  // namespace pocket

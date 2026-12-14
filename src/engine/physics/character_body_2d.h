#pragma once

#include <vector>

#include "engine/physics/collision_object_2d.h"

namespace pocket {

// A body moved by game code with move_and_slide(), as in Godot.
//
// Like Godot, it does not apply gravity by itself: in a side-on game the
// node adds get_gravity() * delta to velocity each tick; a top-down game
// doesn't. The motion mode decides how contacts are read:
//
// - Grounded (side-on): contacts are floor, wall or ceiling, judged
//   against up_direction and floor_max_angle.
// - Floating (top-down): there is no floor or ceiling; every contact is
//   a wall, and the body slides along it.
class CharacterBody2D : public CollisionObject2D {
public:
    enum class MotionMode { Grounded, Floating };

    struct SlideCollision {
        Vec2 normal;
        CollisionObject2D* collider;
    };

    explicit CharacterBody2D(std::string name = "CharacterBody2D")
        : CollisionObject2D(std::move(name)) {}

    Vec2 velocity{};
    MotionMode motion_mode = MotionMode::Grounded;
    Vec2 up_direction{0, -1};
    real_t floor_max_angle = 0.785398f;  // 45 degrees
    int max_slides = 4;

    // Moves by velocity * physics delta, sliding along whatever it hits,
    // and removes the part of velocity that runs into surfaces. Returns
    // true if it hit anything.
    bool move_and_slide();

    bool is_on_floor() const { return on_floor_; }
    bool is_on_wall() const { return on_wall_; }
    bool is_on_ceiling() const { return on_ceiling_; }
    Vec2 get_floor_normal() const { return floor_normal_; }
    Vec2 get_wall_normal() const { return wall_normal_; }
    const std::vector<SlideCollision>& get_slide_collisions() const { return collisions_; }

    // The physics space's default gravity (Godot's get_gravity()).
    Vec2 get_gravity() const;

    Kind kind() const override { return Kind::Character; }

protected:
    // motion_mode ("grounded" or "floating"), up_direction,
    // floor_max_angle (radians), max_slides.
    bool _set(std::string_view key, const Value& value) override;
    void _save_state(StateBuffer& out) const override {
        CollisionObject2D::_save_state(out);
        out.put(velocity);
        out.put(on_floor_);
        out.put(on_wall_);
        out.put(on_ceiling_);
        out.put(floor_normal_);
        out.put(wall_normal_);
        out.put_vector(collisions_);
    }
    void _load_state(StateBuffer& in) override {
        CollisionObject2D::_load_state(in);
        in.get(velocity);
        in.get(on_floor_);
        in.get(on_wall_);
        in.get(on_ceiling_);
        in.get(floor_normal_);
        in.get(wall_normal_);
        in.get_vector(collisions_);
    }

private:
    friend class PhysicsSpace2D;
    void record(Vec2 normal, CollisionObject2D* collider);

    bool on_floor_ = false;
    bool on_wall_ = false;
    bool on_ceiling_ = false;
    Vec2 floor_normal_{};
    Vec2 wall_normal_{};
    std::vector<SlideCollision> collisions_;
};

}  // namespace pocket

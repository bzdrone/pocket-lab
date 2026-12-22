#pragma once

#include <cstdint>
#include <vector>

#include "engine/math.h"
#include "engine/physics/shape_2d.h"

namespace pocket {

class CollisionObject2D;
class CharacterBody2D;
class StateBuffer;

// Every physics object in a SceneTree (Godot keeps this in the physics
// server's space). Objects register when they enter the tree.
//
// Simplification: every pair is checked; fine for dozens of objects. A
// spatial grid comes when a game needs hundreds.
class PhysicsSpace2D {
public:
    Vec2 default_gravity{0, 980};  // Godot's default, in px/s²

    void add(CollisionObject2D* object);
    void remove(CollisionObject2D* object);
    const std::vector<CollisionObject2D*>& get_objects() const { return objects_; }

    // The deepest overlap between `body`'s shapes and any solid object
    // its mask includes. `motion` is the body's latest movement step: a
    // one-way shape only counts when the body is coming down onto it
    // from above by no more than that step.
    bool find_overlap(const CollisionObject2D& body, Vec2 motion, Contact* contact,
                      CollisionObject2D** collider) const;

    // Whether a circle of `radius` can travel from one point to the other
    // without touching a solid object on the layers in `mask`.
    bool is_path_clear(Vec2 from, Vec2 to, real_t radius, uint32_t mask) const;

    // Updates every monitoring Area2D's overlaps and emits its signals.
    // The SceneTree calls this after each physics tick.
    void update_areas();

    // Local step-boundary checkpoint. Nodes own transforms and velocities.
    // The space owns contact ordering and the history between pairs.
    void save_state(StateBuffer& out) const;
    bool load_state(StateBuffer& in);

    // Apply corrections as a batch, then establish overlaps without signals.
    void correct_body(CharacterBody2D& body, Vec2 position, Vec2 velocity);
    void finish_corrections() { refresh_areas(false); }

private:
    void refresh_areas(bool emit);
    std::vector<CollisionObject2D*> objects_;
};

}  // namespace pocket

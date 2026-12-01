#pragma once

#include <vector>

#include "engine/math.h"
#include "engine/physics/shape_2d.h"

namespace pocket {

class CollisionObject2D;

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

    // Updates every monitoring Area2D's overlaps and emits its signals.
    // The SceneTree calls this after each physics tick.
    void update_areas();

private:
    std::vector<CollisionObject2D*> objects_;
};

}  // namespace pocket

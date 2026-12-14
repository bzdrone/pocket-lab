#pragma once

#include <vector>

#include "engine/physics/collision_object_2d.h"
#include "engine/signal.h"

namespace pocket {

// Detects bodies and areas overlapping it, without blocking them: pickups,
// triggers, hitboxes. As in Godot, overlaps are checked after each
// physics tick, and the signals fire then. Detection uses this area's
// mask against the other object's layer.
class Area2D : public CollisionObject2D {
public:
    explicit Area2D(std::string name = "Area2D") : CollisionObject2D(std::move(name)) {}

    Signal<Node2D*> body_entered;
    Signal<Node2D*> body_exited;
    Signal<Area2D*> area_entered;
    Signal<Area2D*> area_exited;

    bool monitoring = true;

    const std::vector<CollisionObject2D*>& get_overlapping_bodies() const { return bodies_; }
    const std::vector<CollisionObject2D*>& get_overlapping_areas() const { return areas_; }

    Kind kind() const override { return Kind::Area; }

protected:
    // monitoring.
    bool _set(std::string_view key, const Value& value) override;
    // Overlaps are state: an area entered during a predicted tick must be
    // entered again after the rollback.
    void _save_state(StateBuffer& out) const override {
        CollisionObject2D::_save_state(out);
        out.put(monitoring);
        out.put_vector(bodies_);
        out.put_vector(areas_);
    }
    void _load_state(StateBuffer& in) override {
        CollisionObject2D::_load_state(in);
        in.get(monitoring);
        in.get_vector(bodies_);
        in.get_vector(areas_);
    }

private:
    friend class PhysicsSpace2D;
    std::vector<CollisionObject2D*> bodies_;
    std::vector<CollisionObject2D*> areas_;
};

}  // namespace pocket

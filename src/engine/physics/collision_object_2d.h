#pragma once

#include <cstdint>
#include <vector>

#include "engine/node2d.h"

namespace pocket {

class CollisionShape2D;

// The base of physics bodies and areas, as in Godot. Its shapes are its
// CollisionShape2D children. Layers say what the object is; masks say
// what it looks for: A collides with (or detects) B when A's mask
// includes one of B's layers.
class CollisionObject2D : public Node2D {
public:
    enum class Kind { Static, Character, Area };

    explicit CollisionObject2D(std::string name) : Node2D(std::move(name)) {}

    uint32_t collision_layer = 1;
    uint32_t collision_mask = 1;

    void set_collision_layer_value(int layer, bool on);  // layer 1..32
    void set_collision_mask_value(int layer, bool on);
    bool can_collide_with(const CollisionObject2D& other) const {
        return (collision_mask & other.collision_layer) != 0;
    }

    virtual Kind kind() const = 0;
    const std::vector<CollisionShape2D*>& get_shapes() const { return shapes_; }

    CollisionObject2D* as_collision_object() override { return this; }

protected:
    // collision_layer, collision_mask (bit values, as in Godot's files).
    bool _set(std::string_view key, const Value& value) override;
    void _save_state(StateBuffer& out) const override {
        Node2D::_save_state(out);
        out.put(collision_layer);
        out.put(collision_mask);
    }
    void _load_state(StateBuffer& in) override {
        Node2D::_load_state(in);
        in.get(collision_layer);
        in.get(collision_mask);
    }

private:
    friend class CollisionShape2D;
    std::vector<CollisionShape2D*> shapes_;
};

// Never moves by itself: walls, floors, roofs.
class StaticBody2D : public CollisionObject2D {
public:
    explicit StaticBody2D(std::string name = "StaticBody2D") : CollisionObject2D(std::move(name)) {}
    Kind kind() const override { return Kind::Static; }
};

}  // namespace pocket

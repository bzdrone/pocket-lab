#pragma once

#include "engine/node2d.h"
#include "engine/physics/shape_2d.h"

namespace pocket {

class CollisionObject2D;

// Gives its parent physics object (a body or area) a shape, as in
// Godot. Must be a direct child of a CollisionObject2D.
class CollisionShape2D : public Node2D {
public:
    explicit CollisionShape2D(Shape2D geometry = {}) : Node2D("CollisionShape2D"), shape(geometry) {}

    Shape2D shape;
    bool disabled = false;
    // Only blocks bodies moving down onto it from above (jump-through
    // platforms). Areas ignore this.
    bool one_way_collision = false;

    CollisionObject2D* get_owner_object() const { return owner_; }

protected:
    // shape (Rectangle(w, h) or Circle(r)), disabled, one_way_collision.
    bool _set(std::string_view key, const Value& value) override;
    void _save_state(StateBuffer& out) const override {
        Node2D::_save_state(out);
        out.put(disabled);
    }
    void _load_state(StateBuffer& in) override {
        Node2D::_load_state(in);
        in.get(disabled);
    }
    void _enter_tree() override;
    void _exit_tree() override;

private:
    CollisionObject2D* owner_ = nullptr;
};

}  // namespace pocket

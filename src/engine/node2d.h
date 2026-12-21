#pragma once

#include <string>

#include "engine/math.h"
#include "engine/node.h"
#include "engine/state_buffer.h"

namespace pocket {

// A node with a 2D position, rotation (radians) and scale, relative to
// the nearest Node2D ancestor, as in Godot.
class Node2D : public Node {
public:
    explicit Node2D(std::string name = "Node2D") : Node(std::move(name)) {}

    Vec2 position{};
    real_t rotation = 0;
    Vec2 scale{1, 1};
    // When false, this node and its children are not drawn (they still
    // process and collide), as with Godot's CanvasItem.visible.
    bool visible = true;

    Transform2D get_transform() const { return Transform2D::from(position, rotation, scale); }
    Transform2D get_global_transform() const;
    // Where the node is drawn. Override it to show a node somewhere other
    // than its simulated position; collision and queries never use it.
    virtual Transform2D get_draw_transform() const { return get_transform(); }
    Vec2 get_global_position() const { return get_global_transform().origin; }

    Node2D* as_node2d() override { return this; }

protected:
    // position, rotation (radians), rotation_degrees, scale, visible.
    bool _set(std::string_view key, const Value& value) override;
    void _save_state(StateBuffer& out) const override {
        out.put(position);
        out.put(rotation);
        out.put(scale);
        out.put(visible);
    }
    void _load_state(StateBuffer& in) override {
        in.get(position);
        in.get(rotation);
        in.get(scale);
        in.get(visible);
    }
};

}  // namespace pocket

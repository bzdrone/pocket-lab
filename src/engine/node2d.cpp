#include "engine/node2d.h"

#include "engine/value.h"

namespace pocket {

Transform2D Node2D::get_global_transform() const {
    // Non-2D nodes in between are skipped, as in Godot.
    for (Node* p = get_parent(); p != nullptr; p = p->get_parent()) {
        if (Node2D* parent2d = p->as_node2d()) {
            return parent2d->get_global_transform() * get_transform();
        }
    }
    return get_transform();
}

bool Node2D::_set(std::string_view key, const Value& value) {
    if (key == "position") return value.get(&position);
    if (key == "rotation") return value.get(&rotation);
    if (key == "rotation_degrees") {
        real_t degrees = 0;
        if (!value.get(&degrees)) return false;
        rotation = degrees * 3.14159265358979f / 180;
        return true;
    }
    if (key == "scale") return value.get(&scale);
    if (key == "visible") return value.get(&visible);
    return Node::_set(key, value);
}

}  // namespace pocket

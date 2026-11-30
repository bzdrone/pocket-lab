#include "engine/node2d.h"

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

}  // namespace pocket

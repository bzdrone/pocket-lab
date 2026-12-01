#include "engine/physics/collision_object_2d.h"

#include <algorithm>

#include "engine/physics/collision_shape_2d.h"

namespace pocket {

namespace {
void set_bit(uint32_t& bits, int layer, bool on) {
    if (layer < 1 || layer > 32) return;
    uint32_t bit = 1u << (layer - 1);
    bits = on ? (bits | bit) : (bits & ~bit);
}
}  // namespace

void CollisionObject2D::set_collision_layer_value(int layer, bool on) {
    set_bit(collision_layer, layer, on);
}

void CollisionObject2D::set_collision_mask_value(int layer, bool on) {
    set_bit(collision_mask, layer, on);
}

void CollisionShape2D::_enter_tree() {
    Node* parent = get_parent();
    owner_ = parent ? parent->as_collision_object() : nullptr;
    if (owner_) owner_->shapes_.push_back(this);
}

void CollisionShape2D::_exit_tree() {
    if (!owner_) return;
    auto& shapes = owner_->shapes_;
    shapes.erase(std::remove(shapes.begin(), shapes.end(), this), shapes.end());
    owner_ = nullptr;
}

}  // namespace pocket

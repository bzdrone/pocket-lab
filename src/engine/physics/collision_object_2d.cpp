#include "engine/physics/collision_object_2d.h"

#include <algorithm>

#include "engine/physics/area_2d.h"
#include "engine/physics/collision_shape_2d.h"
#include "engine/value.h"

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

bool CollisionObject2D::_set(std::string_view key, const Value& value) {
    if (key == "collision_layer") return value.get(&collision_layer);
    if (key == "collision_mask") return value.get(&collision_mask);
    return Node2D::_set(key, value);
}

bool CollisionShape2D::_set(std::string_view key, const Value& value) {
    if (key == "shape") return value.get(&shape);
    if (key == "disabled") return value.get(&disabled);
    if (key == "one_way_collision") return value.get(&one_way_collision);
    return Node2D::_set(key, value);
}

bool Area2D::_set(std::string_view key, const Value& value) {
    if (key == "monitoring") return value.get(&monitoring);
    return CollisionObject2D::_set(key, value);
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

#include "engine/camera_2d.h"

#include <cmath>

#include "engine/scene_tree.h"
#include "engine/value.h"

namespace pocket {

void Camera2D::make_current() {
    if (SceneTree* tree = get_tree()) tree->set_current_camera(this);
}

bool Camera2D::is_current() const {
    SceneTree* tree = get_tree();
    return tree && tree->get_current_camera() == this;
}

Vec2 Camera2D::get_screen_origin(Vec2 viewport_size) const {
    Vec2 center = get_global_position();
    Vec2 origin = center - viewport_size / 2;
    if (origin.x + viewport_size.x > limit_right) origin.x = limit_right - viewport_size.x;
    if (origin.x < limit_left) origin.x = limit_left;
    if (origin.y + viewport_size.y > limit_bottom) origin.y = limit_bottom - viewport_size.y;
    if (origin.y < limit_top) origin.y = limit_top;
    return {std::round(origin.x), std::round(origin.y)};
}

bool Camera2D::_set(std::string_view key, const Value& value) {
    if (key == "enabled") return value.get(&enabled);
    if (key == "limit_left") return value.get(&limit_left);
    if (key == "limit_top") return value.get(&limit_top);
    if (key == "limit_right") return value.get(&limit_right);
    if (key == "limit_bottom") return value.get(&limit_bottom);
    return Node2D::_set(key, value);
}

bool CanvasLayer::_set(std::string_view key, const Value& value) {
    if (key == "layer") return value.get(&layer);
    if (key == "offset") return value.get(&offset);
    return Node::_set(key, value);
}

}  // namespace pocket

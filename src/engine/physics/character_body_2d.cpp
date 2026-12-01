#include "engine/physics/character_body_2d.h"

#include <algorithm>
#include <cmath>

#include "engine/physics/collision_shape_2d.h"
#include "engine/physics/physics_space_2d.h"
#include "engine/scene_tree.h"
#include "engine/value.h"

namespace pocket {

namespace {
constexpr real_t kMinMotion = 1e-4f;
constexpr int kMaxPushes = 4;  // overlaps resolved per step (corners)
}  // namespace

bool CharacterBody2D::_set(std::string_view key, const Value& value) {
    if (key == "motion_mode") {
        std::string mode;
        if (!value.get(&mode)) return false;
        if (mode == "grounded") motion_mode = MotionMode::Grounded;
        else if (mode == "floating") motion_mode = MotionMode::Floating;
        else return false;
        return true;
    }
    if (key == "up_direction") return value.get(&up_direction);
    if (key == "floor_max_angle") return value.get(&floor_max_angle);
    if (key == "max_slides") return value.get(&max_slides);
    return CollisionObject2D::_set(key, value);
}

Vec2 CharacterBody2D::get_gravity() const {
    SceneTree* tree = get_tree();
    return tree ? tree->physics_space().default_gravity : Vec2{};
}

void CharacterBody2D::record(Vec2 normal, CollisionObject2D* collider) {
    collisions_.push_back({normal, collider});
    if (motion_mode == MotionMode::Floating) {
        on_wall_ = true;
        wall_normal_ = normal;
        return;
    }
    real_t limit = std::cos(floor_max_angle) - 0.01f;
    real_t along_up = normal.dot(up_direction);
    if (along_up >= limit) {
        on_floor_ = true;
        floor_normal_ = normal;
    } else if (along_up <= -limit) {
        on_ceiling_ = true;
    } else {
        on_wall_ = true;
        wall_normal_ = normal;
    }
}

bool CharacterBody2D::move_and_slide() {
    SceneTree* tree = get_tree();
    if (!tree) return false;
    const PhysicsSpace2D& space = tree->physics_space();
    const real_t dt = static_cast<real_t>(tree->get_physics_delta());

    on_floor_ = on_wall_ = on_ceiling_ = false;
    floor_normal_ = wall_normal_ = {};
    collisions_.clear();

    // Step no further than half the smallest shape, so fast bodies
    // can't pass through thin walls.
    real_t step_limit = 0;
    for (const CollisionShape2D* s : get_shapes()) {
        if (s->disabled) continue;
        real_t half = std::max<real_t>(0.5f, s->shape.min_half_extent());
        step_limit = step_limit == 0 ? half : std::min(step_limit, half);
    }
    Vec2 motion = velocity * dt;
    if (step_limit == 0) {  // no shapes: just move
        position += motion;
        return false;
    }

    for (int slide = 0; slide < max_slides && motion.length() > kMinMotion; ++slide) {
        int steps = std::max(1, static_cast<int>(std::ceil(motion.length() / step_limit)));
        Vec2 step = motion / static_cast<real_t>(steps);
        bool hit = false;
        for (int i = 0; i < steps && !hit; ++i) {
            position += step;
            // Push out of everything this step ran into.
            Vec2 normals[kMaxPushes];
            int count = 0;
            Contact contact;
            CollisionObject2D* collider = nullptr;
            while (count < kMaxPushes && space.find_overlap(*this, step, &contact, &collider)) {
                position += contact.normal * contact.depth;
                record(contact.normal, collider);
                normals[count++] = contact.normal;
            }
            if (count == 0) continue;
            hit = true;
            // Slide: keep the remaining motion and the velocity, minus
            // the parts that run into the surfaces hit.
            motion = step * static_cast<real_t>(steps - i - 1);
            for (int n = 0; n < count; ++n) {
                real_t into = motion.dot(normals[n]);
                if (into < 0) motion -= normals[n] * into;
                real_t v_into = velocity.dot(normals[n]);
                if (v_into < 0) velocity -= normals[n] * v_into;
            }
        }
        if (!hit) break;
    }
    return !collisions_.empty();
}

}  // namespace pocket

#include "engine/physics/physics_space_2d.h"

#include <algorithm>
#include <cmath>

#include "engine/physics/area_2d.h"
#include "engine/physics/character_body_2d.h"
#include "engine/physics/collision_shape_2d.h"

namespace pocket {

namespace {

// A one-way shape blocks only a body coming down onto it from above, by
// no more than its latest step (plus this margin).
constexpr real_t kOneWayMargin = 1;

bool objects_overlap(const CollisionObject2D& a, const CollisionObject2D& b) {
    for (const CollisionShape2D* sa : a.get_shapes()) {
        if (sa->disabled) continue;
        Vec2 pa = sa->get_global_position();
        for (const CollisionShape2D* sb : b.get_shapes()) {
            if (sb->disabled) continue;
            Contact c;
            if (collide_shapes(sa->shape, pa, sb->shape, sb->get_global_position(), &c)) return true;
        }
    }
    return false;
}

bool contains(const std::vector<CollisionObject2D*>& list, const CollisionObject2D* object) {
    return std::find(list.begin(), list.end(), object) != list.end();
}

}  // namespace

void PhysicsSpace2D::add(CollisionObject2D* object) { objects_.push_back(object); }

void PhysicsSpace2D::remove(CollisionObject2D* object) {
    objects_.erase(std::remove(objects_.begin(), objects_.end(), object), objects_.end());
    // Areas that held it see it leave, as in Godot.
    for (CollisionObject2D* o : objects_) {
        if (o->kind() != CollisionObject2D::Kind::Area) continue;
        auto* area = static_cast<Area2D*>(o);
        if (contains(area->bodies_, object)) {
            area->bodies_.erase(std::remove(area->bodies_.begin(), area->bodies_.end(), object),
                                area->bodies_.end());
            area->body_exited.emit(object);
        }
        if (contains(area->areas_, object)) {
            area->areas_.erase(std::remove(area->areas_.begin(), area->areas_.end(), object),
                               area->areas_.end());
            area->area_exited.emit(static_cast<Area2D*>(object));
        }
    }
}

bool PhysicsSpace2D::find_overlap(const CollisionObject2D& body, Vec2 motion, Contact* contact,
                                  CollisionObject2D** collider) const {
    bool found = false;
    Contact best;
    for (CollisionObject2D* other : objects_) {
        if (other == &body || other->kind() == CollisionObject2D::Kind::Area) continue;
        if (!body.can_collide_with(*other)) continue;
        for (const CollisionShape2D* os : other->get_shapes()) {
            if (os->disabled) continue;
            Vec2 op = os->get_global_position();
            for (const CollisionShape2D* bs : body.get_shapes()) {
                if (bs->disabled) continue;
                Contact c;
                if (!collide_shapes(bs->shape, bs->get_global_position(), os->shape, op, &c)) continue;
                if (os->one_way_collision) {
                    bool pushed_up = c.normal.y < -0.7f;
                    bool coming_down = motion.y > 0;
                    if (!pushed_up || !coming_down || c.depth > motion.y + kOneWayMargin) continue;
                }
                if (!found || c.depth > best.depth) {
                    best = c;
                    *collider = other;
                    found = true;
                }
            }
        }
    }
    if (found) *contact = best;
    return found;
}

bool PhysicsSpace2D::is_path_clear(Vec2 from, Vec2 to, real_t radius, uint32_t mask) const {
    const Vec2 motion = to - from;
    for (const CollisionObject2D* object : objects_) {
        if (object->kind() == CollisionObject2D::Kind::Area || (object->collision_layer & mask) == 0) continue;
        for (const CollisionShape2D* node : object->get_shapes()) {
            if (node->disabled) continue;
            const Vec2 start = from - node->get_global_position();
            if (node->shape.type == Shape2D::Type::Circle) {
                const real_t length_squared = motion.dot(motion);
                const real_t t = length_squared > 0 ? std::clamp(-start.dot(motion) / length_squared, 0.0f, 1.0f) : 0;
                if ((start + motion * t).length() < node->shape.radius + radius) return false;
                continue;
            }
            // The part of the way inside the rectangle, grown by the radius.
            const Vec2 half{node->shape.size.x / 2 + radius, node->shape.size.y / 2 + radius};
            real_t enter = 0;
            real_t leave = 1;
            auto clip = [&](real_t position, real_t step, real_t extent) {
                if (step == 0) {
                    if (std::fabs(position) >= extent) leave = -1;
                    return;
                }
                const real_t a = (-extent - position) / step;
                const real_t b = (extent - position) / step;
                enter = std::max(enter, std::min(a, b));
                leave = std::min(leave, std::max(a, b));
            };
            clip(start.x, motion.x, half.x);
            clip(start.y, motion.y, half.y);
            if (enter < leave) return false;
        }
    }
    return true;
}

void PhysicsSpace2D::save_state(StateBuffer& out) const {
    out.put(default_gravity);
    out.put_vector(objects_);
    for (auto* o : objects_) {
        if (o->kind() != CollisionObject2D::Kind::Area) continue;
        const auto* area = static_cast<const Area2D*>(o);
        out.put_vector(area->bodies_);
        out.put_vector(area->areas_);
    }
}

bool PhysicsSpace2D::load_state(StateBuffer& in) {
    Vec2 gravity;
    std::vector<CollisionObject2D*> order;
    in.get(gravity);
    in.get_vector(order);
    // Equal-depth contacts use registration order. Never revive removed nodes.
    if (!in.ok() || !std::is_permutation(order.begin(), order.end(), objects_.begin(), objects_.end())) return false;
    default_gravity = gravity;
    objects_.swap(order);
    for (auto* o : objects_) {
        if (o->kind() != CollisionObject2D::Kind::Area) continue;
        auto* area = static_cast<Area2D*>(o);
        in.get_vector(area->bodies_);
        in.get_vector(area->areas_);
    }
    return in.ok();
}

void PhysicsSpace2D::correct_body(CharacterBody2D& body, Vec2 position, Vec2 velocity) {
    body.position = position;
    body.velocity = velocity;
    body.on_floor_ = body.on_wall_ = body.on_ceiling_ = false;
    body.floor_normal_ = body.wall_normal_ = {};
    body.collisions_.clear();
}

void PhysicsSpace2D::update_areas() { refresh_areas(true); }

void PhysicsSpace2D::refresh_areas(bool emit) {
    struct Event {
        Area2D* area;
        CollisionObject2D* other;
        bool entered;
    };
    std::vector<Event> events;

    for (CollisionObject2D* o : objects_) {
        if (o->kind() != CollisionObject2D::Kind::Area) continue;
        auto* area = static_cast<Area2D*>(o);
        std::vector<CollisionObject2D*> bodies;
        std::vector<CollisionObject2D*> areas;
        if (area->monitoring) {
            for (CollisionObject2D* other : objects_) {
                if (other == area || !area->can_collide_with(*other)) continue;
                if (!objects_overlap(*area, *other)) continue;
                (other->kind() == CollisionObject2D::Kind::Area ? areas : bodies).push_back(other);
            }
        }
        for (CollisionObject2D* b : area->bodies_) {
            if (!contains(bodies, b)) events.push_back({area, b, false});
        }
        for (CollisionObject2D* b : bodies) {
            if (!contains(area->bodies_, b)) events.push_back({area, b, true});
        }
        for (CollisionObject2D* a : area->areas_) {
            if (!contains(areas, a)) events.push_back({area, a, false});
        }
        for (CollisionObject2D* a : areas) {
            if (!contains(area->areas_, a)) events.push_back({area, a, true});
        }
        area->bodies_ = std::move(bodies);
        area->areas_ = std::move(areas);
    }

    if (!emit) return;
    // Signals fire after every area is updated, so handlers see a
    // consistent state. Free nodes from handlers with queue_free().
    for (const Event& e : events) {
        if (e.other->kind() == CollisionObject2D::Kind::Area) {
            auto* other = static_cast<Area2D*>(e.other);
            (e.entered ? e.area->area_entered : e.area->area_exited).emit(other);
        } else {
            (e.entered ? e.area->body_entered : e.area->body_exited).emit(e.other);
        }
    }
}

}  // namespace pocket

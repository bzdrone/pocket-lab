#include "engine/physics/physics_space_2d.h"

#include <algorithm>

#include "engine/physics/area_2d.h"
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

void PhysicsSpace2D::update_areas() {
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

#pragma once

#include "engine/physics/character_body_2d.h"

namespace pocket {

class Node;
class NodeRegistry;

// Read-only vehicle state exposed to controllers. The combat module
// applies their commands and owns movement, damage, and firing.
class ControlledVehicle : public CharacterBody2D {
public:
    using CharacterBody2D::CharacterBody2D;

    real_t heading = 0;
    real_t turret_heading = 0;

    virtual const Node2D* nearest_opponent() const = 0;
    virtual real_t shown(real_t heading) const = 0;
};

struct Drive {
    // Fractions of the vehicle's maximum turn rate and drive speed.
    real_t turn = 0;
    real_t drive = 0;
};

class Controller : public Node {
public:
    explicit Controller(std::string name) : Node(std::move(name)) { add_to_group("controllers"); }

    virtual void possessed(const ControlledVehicle&) {}
    virtual void respawned(const ControlledVehicle&) {}
    // Drive runs before movement. Aim and fire are evaluated after movement.
    virtual Drive drive(const ControlledVehicle& vehicle, double delta) = 0;
    virtual real_t aim_heading(const ControlledVehicle& vehicle) { return vehicle.turret_heading; }
    virtual bool wants_fire(const ControlledVehicle&) { return false; }
};

void register_vehicle_combat_types(NodeRegistry& registry);
int combat_player_id(const Node& node);  // 0 for a node other than Player

}  // namespace pocket

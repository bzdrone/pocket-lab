#pragma once

namespace pocket {

class Node;
class NodeRegistry;

void register_vehicle_combat_types(NodeRegistry& registry);
int combat_player_id(const Node& node);  // 0 for a node other than Player

}  // namespace pocket

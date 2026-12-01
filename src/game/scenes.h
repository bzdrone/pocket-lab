#pragma once

// The game's node types, registered by name for scene files. Layouts live
// in scenes/*.scene; behaviour lives in these C++ classes, the way a
// Godot script is attached to a node.

namespace pocket {

class NodeRegistry;

void register_common_types(NodeRegistry& registry);   // common.h
void register_side_types(NodeRegistry& registry);     // Runner, Patroller, Backdrop
void register_town_sweep_types(NodeRegistry& registry);  // Streets and waves
void register_input_types(NodeRegistry& registry);    // PenTrail, InputReadout

// The engine's types, shared features and all lab scenes.
void register_game_types(NodeRegistry& registry);

}  // namespace pocket

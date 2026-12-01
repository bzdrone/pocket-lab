#pragma once

// The game's node types, registered by name for scene files. Layouts live
// in scenes/*.scene; behaviour lives in these C++ classes, the way a
// Godot script is attached to a node.

namespace pocket {

class NodeRegistry;

void register_common_types(NodeRegistry& registry);   // common.h
void register_side_types(NodeRegistry& registry);     // Runner, Patroller, Backdrop
void register_topdown_types(NodeRegistry& registry);  // Tank, Streets
void register_input_types(NodeRegistry& registry);    // PenTrail, InputReadout

// The engine's types plus all of the above.
void register_game_types(NodeRegistry& registry);

}  // namespace pocket

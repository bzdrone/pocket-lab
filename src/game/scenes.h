#pragma once

// The game's node types, registered by name for scene files. Layouts live
// in scenes/*.scene; behaviour lives in these C++ classes, the way a
// Godot script is attached to a node.

namespace pocket {

class Canvas;
class Input;
class Node;
class NodeRegistry;
class SceneTree;

void register_common_types(NodeRegistry& registry);   // common.h
void register_side_types(NodeRegistry& registry);     // Runner, Patroller, Backdrop
void register_town_sweep_types(NodeRegistry& registry);  // Streets and waves
void register_time_to_spare_types(NodeRegistry& registry);  // Time to Spare rally
void register_wheels_up_types(NodeRegistry& registry);  // Wheels Up flight
void register_wheels_up_escape_types(NodeRegistry& registry);
void register_wheels_up_pursuit_types(NodeRegistry& registry);
void register_afterparty_types(NodeRegistry& registry);
void register_input_types(NodeRegistry& registry);    // PenTrail, InputReadout
void register_menu_types(NodeRegistry& registry);     // LabMenu, MenuEntry
void register_online_types(NodeRegistry& registry);   // OnlineScreen
void register_servers_types(NodeRegistry& registry);  // ServersScreen
void register_room_types(NodeRegistry& registry);     // RoomScreen
void register_pause_menu_type(NodeRegistry& registry);  // PauseMenu

// Shared upper-right button for submenus and the replay library.
void draw_menu_back(Canvas& canvas, const Input& input);
bool menu_back_requested(const Input& input, bool tapped);

// Root-level handler for "back" (Esc / Select / Menu): returns to menu when
// launched from menu, or quits otherwise.
void add_back_navigator(Node* root, bool return_to_menu);
bool back_returns_to_menu(const SceneTree* tree);
void trigger_back(SceneTree* tree);

// The engine's types, shared features and all lab scenes.
void register_game_types(NodeRegistry& registry);

}  // namespace pocket

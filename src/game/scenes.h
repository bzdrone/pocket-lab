#pragma once

#include <memory>
#include <string_view>

#include "engine/node.h"

namespace pocket {

// The test scenes. Each has one node in the "players" group.
std::unique_ptr<Node> make_side_scene();     // side-on platformer
std::unique_ptr<Node> make_topdown_scene();  // top-down driving
std::unique_ptr<Node> make_input_scene();    // pen, touch and mouse readout

// By name ("side", "topdown", "input"); nullptr if unknown.
std::unique_ptr<Node> make_scene(std::string_view name);

}  // namespace pocket

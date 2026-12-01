#pragma once

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "engine/node.h"
#include "engine/value.h"

namespace pocket {

// Scene files: a text format inspired by Godot's .tscn. A file is a list
// of node sections in tree order; the first has no parent and becomes
// the scene's root:
//
//   [scene format=1]
//
//   [node name="Side" type="Level"]
//   gravity = Vector2(0, 1960)
//
//   [node name="Player" type="Runner" parent="."]
//   position = Vector2(80, 400)
//
//   [node name="Camera2D" type="Camera2D" parent="Player"]
//   limit_right = 1440
//
// `parent` is a path from the root: "." is the root itself, "Player" a
// child of it, "Player/Arm" a grandchild. Properties are `key = value`
// lines (see Value for the value syntax), handed to the node's _set().
// Comments start with ';'. Unlike Godot, there are no sub-resources,
// signal connections or nested scene instances yet.

// Makes nodes by type name: the engine's own types and the game's.
class NodeRegistry {
public:
    using Factory = std::function<std::unique_ptr<Node>()>;

    void add(std::string name, Factory factory);
    template <typename T>
    void add(std::string name) {
        add(std::move(name), [] { return std::make_unique<T>(); });
    }
    std::unique_ptr<Node> create(std::string_view name) const;
    bool has(std::string_view name) const;

private:
    struct Entry {
        std::string name;
        Factory factory;
    };
    std::vector<Entry> entries_;
};

// Registers Node, Node2D, the physics nodes, Camera2D and CanvasLayer.
void register_engine_types(NodeRegistry& registry);

struct SceneError {
    std::string source;  // file name, or what the caller called the text
    int line = 0;        // 1-based; 0 when the error isn't on a line
    std::string message;

    std::string to_string() const;
};

// Builds a scene from text. Returns nullptr and fills `error` on failure.
std::unique_ptr<Node> load_scene(std::string_view text, const NodeRegistry& registry,
                                 std::string_view source, SceneError* error);
std::unique_ptr<Node> load_scene_file(const std::string& path, const NodeRegistry& registry,
                                      SceneError* error);

// Parses one value, as written after `=` in a scene file. Returns false
// and sets `error` on failure. Exposed for tests.
bool parse_value(std::string_view text, Value* out, std::string* error);

}  // namespace pocket

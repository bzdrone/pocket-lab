#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "engine/math.h"

namespace pocket {

class Camera2D;
class Canvas;
class CanvasLayer;
class CollisionObject2D;
class Node2D;
class SceneTree;
class Sprite2D;
class StateBuffer;
struct Value;

// The base of everything in a scene, as in Godot. A node has a name, a
// parent, owned children and groups, and receives lifecycle callbacks
// once it is inside a SceneTree:
//
//   _enter_tree()          parent first, then children
//   _ready()               children first, then parent; once per node
//   _physics_process(dt)   every fixed tick, parent first
//   _process(dt)           every rendered frame, parent first
//   _draw(canvas)          every rendered frame, parent first (children
//                          draw on top), in the node's local coordinates.
//                          Unlike Godot, any node may draw (not only
//                          CanvasItems), and there is no queue_redraw():
//                          everything redraws each frame
//   _exit_tree()           children first, then parent
//
// Parents own their children. Free nodes with queue_free(), which waits
// until the end of the current tick or frame; removing a child directly
// while the tree is processing is unsafe.
class Node {
public:
    explicit Node(std::string name = "Node");
    virtual ~Node();

    Node(const Node&) = delete;
    Node& operator=(const Node&) = delete;

    const std::string& get_name() const { return name_; }
    void set_name(std::string name) { name_ = std::move(name); }

    // --- Tree structure ---
    Node* add_child(std::unique_ptr<Node> child);
    template <typename T, typename... Args>
    T* add_child(Args&&... args) {
        auto child = std::make_unique<T>(std::forward<Args>(args)...);
        T* raw = child.get();
        add_child(std::move(child));
        return raw;
    }
    std::unique_ptr<Node> remove_child(Node* child);

    Node* get_parent() const { return parent_; }
    int get_child_count() const { return static_cast<int>(children_.size()); }
    Node* get_child(int index) const;
    // Godot-style paths: "Child", "Child/Grandchild", "..", "../Sibling",
    // or absolute "/root/Main/Player". Returns nullptr if not found.
    Node* get_node(std::string_view path) const;

    // --- Groups ---
    void add_to_group(std::string_view group);
    void remove_from_group(std::string_view group);
    bool is_in_group(std::string_view group) const;

    // --- Properties ---
    // Sets a property by name, as scene files do (Godot's Object.set()).
    // Returns false if this node has no such property or the value has
    // the wrong type.
    bool set(std::string_view key, const Value& value) { return _set(key, value); }

    // --- Tree membership and freeing ---
    enum class ProcessMode : uint8_t {
        Inherit,
        Pausable,
        WhenPaused,
        Always,
    };

    ProcessMode process_mode = ProcessMode::Inherit;
    bool can_process() const;

    bool is_inside_tree() const { return tree_ != nullptr; }
    SceneTree* get_tree() const { return tree_; }
    void queue_free();
    bool is_queued_for_deletion() const { return queued_for_deletion_; }

    // Without RTTI there is no dynamic_cast; engine node types say what
    // they are here.
    virtual Node2D* as_node2d() { return nullptr; }
    virtual CollisionObject2D* as_collision_object() { return nullptr; }
    virtual Camera2D* as_camera2d() { return nullptr; }
    virtual CanvasLayer* as_canvas_layer() { return nullptr; }
    virtual Sprite2D* as_sprite2d() { return nullptr; }

protected:
    virtual void _enter_tree() {}
    virtual void _ready() {}
    virtual void _physics_process(double delta) { (void)delta; }
    virtual void _process(double delta) { (void)delta; }
    virtual void _draw(Canvas& canvas) { (void)canvas; }
    virtual void _exit_tree() {}
    // Handles one property; subclasses handle theirs, then pass anything
    // else on to their base class's _set().
    virtual bool _set(std::string_view key, const Value& value);
    // Rollback state (see SceneTree::save_state): what a predicted tick may
    // change. Types write theirs after calling the base, and read in the same
    // order. Leave out state that _process() changes on the local clock.
    virtual void _save_state(StateBuffer& out) const { (void)out; }
    virtual void _load_state(StateBuffer& in) { (void)in; }

private:
    friend class SceneTree;

    bool can_process_when(bool tree_paused) const;
    void propagate_enter_tree(SceneTree* tree);
    void propagate_ready();
    void propagate_exit_tree();
    void propagate_physics_process(double delta, bool tree_paused);
    void propagate_process(double delta, bool tree_paused);
    // Draws this subtree; `parent_transform` maps the parent's local
    // coordinates to screen pixels. CanvasLayer subtrees are skipped here
    // and drawn by the SceneTree afterwards.
    void propagate_draw(Canvas& canvas, const Transform2D& parent_transform);
    std::vector<Node*> child_snapshot() const;

    std::string name_;
    Node* parent_ = nullptr;
    SceneTree* tree_ = nullptr;
    std::vector<std::unique_ptr<Node>> children_;
    std::vector<std::string> groups_;
    bool ready_done_ = false;
    bool queued_for_deletion_ = false;
};

}  // namespace pocket

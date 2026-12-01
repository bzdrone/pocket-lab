#pragma once

#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

#include "engine/input.h"
#include "engine/node.h"
#include "engine/physics/physics_space_2d.h"

namespace pocket {

// Owns the root node and runs the main loop's two clocks, as in Godot:
//
// - Physics ticks at a fixed rate (default 60 Hz): _physics_process,
//   then Area2D overlap signals. Each tick has a number, counted from
//   zero.
// - Process frames at whatever rate the platform draws: _process, then
//   drawing. Use them for presentation only.
//
// advance(elapsed) runs as many physics ticks as the elapsed real time
// covers (up to a cap), then one process frame.
class SceneTree {
public:
    explicit SceneTree(int physics_ticks_per_second = 60);
    ~SceneTree();

    SceneTree(const SceneTree&) = delete;
    SceneTree& operator=(const SceneTree&) = delete;

    Node* get_root() const { return root_.get(); }
    Input& input() { return input_; }
    const Input& input() const { return input_; }
    PhysicsSpace2D& physics_space() { return physics_space_; }
    const PhysicsSpace2D& physics_space() const { return physics_space_; }

    // Runs physics ticks for `elapsed` seconds of real time, then one
    // process frame. Returns the number of physics ticks run.
    int advance(double elapsed);
    // Runs exactly one physics tick, without a process frame.
    void step_physics();

    // --- Drawing ---
    // Size of the game screen in pixels (Godot's viewport size). The
    // design size: 720×480, the RG34XXSP's native screen.
    Vec2 viewport_size{720, 480};
    // Draws the world through the current camera, then (if enabled) the
    // collision shapes, then each CanvasLayer in screen space. Platforms
    // call this once per frame, after advance().
    void draw(Canvas& canvas);
    // Maps world coordinates to screen pixels: the current camera's view.
    Transform2D get_canvas_transform() const;
    // Screen pixels (such as a pointer position) to world coordinates.
    Vec2 screen_to_world(Vec2 screen) const;
    // Draw every collision shape on top of the world (Godot's "Visible
    // Collision Shapes" debug option).
    bool debug_collisions = false;

    Camera2D* get_current_camera() const { return current_camera_; }
    void set_current_camera(Camera2D* camera) { current_camera_ = camera; }

    // --- Clocks ---
    uint64_t get_physics_tick() const { return physics_tick_; }
    uint64_t get_frame() const { return frame_; }
    int get_physics_ticks_per_second() const { return ticks_per_second_; }
    double get_physics_delta() const { return physics_delta_; }
    // How far between the last tick and the next one this frame is, from
    // 0 to 1 (Godot's Engine.get_physics_interpolation_fraction()).
    double get_physics_interpolation_fraction() const;

    // If a frame covers more than this many ticks, the rest of the
    // backlog is dropped rather than letting the game fall further behind.
    int max_physics_steps_per_frame = 8;

    // Nodes in the group, in tree order.
    std::vector<Node*> get_nodes_in_group(std::string_view group) const;

    void quit() { quitting_ = true; }
    bool is_quitting() const { return quitting_; }

private:
    friend class Node;
    void node_entered(Node* node);
    void node_exiting(Node* node);
    void queue_delete(Node* node);
    void unqueue_delete(Node* node);
    void flush_deletes();
    void draw_collision_shapes(Canvas& canvas, const Transform2D& world) const;

    // Declared before root_ so it outlives the nodes that unregister.
    PhysicsSpace2D physics_space_;
    std::unique_ptr<Node> root_;
    Input input_;
    Camera2D* current_camera_ = nullptr;
    std::vector<Node*> delete_queue_;
    int ticks_per_second_;
    double physics_delta_;
    double accumulator_ = 0;
    uint64_t physics_tick_ = 0;
    uint64_t frame_ = 0;
    bool quitting_ = false;
};

}  // namespace pocket

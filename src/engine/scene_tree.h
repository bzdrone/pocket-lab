#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "engine/audio.h"
#include "engine/input.h"
#include "engine/node.h"
#include "engine/physics/physics_space_2d.h"

namespace pocket {

class NodeRegistry;
class SaveData;
class StateBuffer;
class ScoreReporter;
class ServerSession;
class Trace;
struct SceneError;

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
class OnlineAccount;
class SceneTree;

// Which kind of tick is being simulated, when a session predicts ahead of
// the agreed state. Only two moments may create feedback (sounds and
// cosmetic effects): the present tick, for responsive feedback that may be
// wrong, and a newly agreed tick, for certain outcomes. Live ticks are
// both at once (no prediction, or the first time a tick is shown is when
// it's agreed). Re-predicted ticks create none.
enum class TickRole : uint8_t { Live, Agreed, Repredicted, Present };
enum class Feedback : uint8_t { Responsive, Certain };

// Optional session driver: for each local fixed-time input opportunity,
// consume zero or more agreed inputs by calling step_physics().
class TickDriver {
public:
    virtual ~TickDriver() = default;
    virtual void advance_input_tick(SceneTree& tree) = 0;
};

class SceneTree {
public:
    explicit SceneTree(int physics_ticks_per_second = 60);
    ~SceneTree();

    SceneTree(const SceneTree&) = delete;
    SceneTree& operator=(const SceneTree&) = delete;

    Node* get_root() const { return root_.get(); }
    Audio& audio() { return audio_; }
    const Audio& audio() const { return audio_; }
    Input& input() { return input_; }
    const Input& input() const { return input_; }
    PhysicsSpace2D& physics_space() { return physics_space_; }
    const PhysicsSpace2D& physics_space() const { return physics_space_; }

    // Runs physics ticks for `elapsed` seconds of real time, then one
    // process frame. Returns the number of physics ticks run.
    int advance(double elapsed);
    TickDriver* tick_driver = nullptr;  // optional, non-owning
    double get_physics_remainder() const { return accumulator_; }
    // Runs exactly one physics tick, without a process frame.
    void step_physics();

    // --- Rollback ---
    // Runs one predicted physics tick of the current scene: no input edges,
    // no simulation trace, and nothing outside the scene. A predicted tick
    // may only change state on nodes that already exist; adding, removing
    // or freeing a node outside cosmetic_root is reported as a violation.
    void step_predicted();
    // Client presentation and input edges without stepping an authoritative scene.
    void finish_client_tick();
    // Advance disjoint subtrees at a specified prediction tick. Other bodies
    // remain registered and collidable. The caller owns the local timeline.
    void step_prediction_group(const std::vector<Node*>& roots, uint64_t tick, double delta);
    bool is_predicting() const { return predicting_; }
    // Writes the current scene's rollback state and the tick number.
    void save_state(StateBuffer& out) const;
    // Restores it into the same nodes. False if the tree has changed since.
    bool load_state(StateBuffer& in);
    TickRole tick_role = TickRole::Live;
    // The newest local tick: where responsive feedback is shown from.
    uint64_t present_tick = 0;
    bool allows(Feedback feedback) const {
        switch (tick_role) {
            case TickRole::Live: return true;
            case TickRole::Agreed: return feedback == Feedback::Certain;
            case TickRole::Present: return feedback == Feedback::Responsive;
            case TickRole::Repredicted: return false;
        }
        return false;
    }
    // Optional, non-owning: where cosmetic nodes live. They may read the
    // simulation, never change it, and aren't rolled back.
    Node* cosmetic_root = nullptr;
    bool is_cosmetic(const Node* node) const;
    // Called before any tree change; counts changes made by a predicted tick.
    void check_tree_change(const Node* node);
    int get_prediction_violations() const { return prediction_violations_; }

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
    // Freezes Pausable physics, overlaps, and _process() until cleared.
    bool paused = false;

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

    // --- Scenes ---
    // Where "res://" paths point (the folder the game's scenes and assets
    // are in), and the node types scene files may use. Set both before
    // loading scenes.
    std::string res_root = ".";
    const NodeRegistry* registry = nullptr;
    // The installation's online account, shared by every game; null when
    // the entry point has none (headless runs and tests). See docs/ONLINE.md.
    OnlineAccount* online = nullptr;
    // Optional local save and calendar services. Headless runs leave this null.
    SaveData* saves = nullptr;
    // Games enqueue qualifying online results here, never on the account itself.
    ScoreReporter* score_reports = nullptr;
    // Server browser and hosting session, when online services are enabled.
    ServerSession* server_session = nullptr;
    // What the place the game runs offers. Menus hide the rest: a web page
    // can't quit, and may have no sign-in or rooms.
    bool has_online = true;
    bool has_servers = true;  // hosting and browsing rooms; needs has_online
    bool can_quit = true;
    // Optional --service-url CLI override for testing against a local backend.
    std::string service_url_override;
    // Unattended play (--autoplay): games that support it play the local
    // player themselves, through the same input actions a player uses. The
    // player can take over (Input::is_player_in_control).
    bool autoplay = false;

    // "res://x" -> res_root + "/x"; other paths are returned as they are.
    std::string resolve_path(std::string_view path) const;

    // Builds a new copy of a scene file's nodes (Godot's
    // load(path).instantiate()); the caller adds it to the tree. Files are
    // read once and cached. Returns nullptr and fills `error` on failure.
    std::unique_ptr<Node> instantiate(std::string_view path, SceneError* error);

    // The current scene: a child of the root, replaced by these calls.
    Node* get_current_scene() const { return current_scene_; }
    const std::string& get_current_scene_path() const { return current_scene_path_; }
    // Loads a scene file and makes it the current scene right away.
    // Returns false (keeping the old scene) and fills `error` on failure.
    bool change_scene_now(std::string_view path, SceneError* error);
    // As above, but at the end of the current frame, so it is safe from
    // inside callbacks (Godot's change_scene_to_file). Failures are
    // printed and the old scene stays.
    void change_scene_to_file(std::string_view path);
    // Loads the current scene's file again, from the start.
    void reload_current_scene() { change_scene_to_file(current_scene_path_); }
    bool is_quitting() const { return quitting_; }

    // For a build that downloads its files while it runs: whether a scene's
    // files are here. While they aren't, change_scene_to_file() keeps the old
    // scene and run_frame() runs nothing, so the new scene starts on the tick
    // it would have started on without the wait. Unset, every scene is ready.
    std::function<bool(std::string_view path)> is_scene_ready;
    // Makes a scene change that was waiting. False while there is still a wait.
    bool finish_scene_change();

    // Optional, non-owning traces. Simulation values and facts about the
    // local loop must not share a positional stream.
    Trace* sim_trace = nullptr;
    Trace* local_trace = nullptr;
    bool has_trace_error() const;

private:
    friend class Node;
    void node_entered(Node* node);
    void node_exiting(Node* node);
    void queue_delete(Node* node);
    void unqueue_delete(Node* node);
    void flush_deletes();
    void apply_pending_scene();
    void draw_collision_shapes(Canvas& canvas, const Transform2D& world) const;

    // Declared before root_ so it outlives the nodes that unregister.
    PhysicsSpace2D physics_space_;
    std::unique_ptr<Node> root_;
    Node* current_scene_ = nullptr;
    std::string current_scene_path_;
    std::string pending_scene_path_;
    struct CachedFile {
        std::string path;
        std::string text;
    };
    std::vector<CachedFile> file_cache_;
    Audio audio_;
    Input input_;
    Camera2D* current_camera_ = nullptr;
    std::vector<Node*> delete_queue_;
    int ticks_per_second_;
    double physics_delta_;
    double accumulator_ = 0;
    uint64_t physics_tick_ = 0;
    uint64_t frame_ = 0;
    bool quitting_ = false;
    bool predicting_ = false;
    int prediction_violations_ = 0;
};

}  // namespace pocket

#pragma once

#include <vector>

#include "engine/math.h"
#include "engine/node.h"
#include "engine/state_buffer.h"

namespace pocket {

class SceneTree;

using NavNodeId = int;
constexpr NavNodeId kInvalidNavNode = -1;

// Directed weighted edge in a navigation graph.
struct NavEdge {
    NavNodeId to = kInvalidNavNode;
    real_t cost = 1;
};

// Planned route returned by find_path().
struct NavPath {
    std::vector<NavNodeId> nodes;
    std::vector<Vec2> waypoints;
    bool reachable = false;
};

// Temporary extra cost on a directed edge (e.g., to route around congestion).
// Set extra_cost to +infinity to treat the edge as blocked.
struct NavEdgePenalty {
    NavNodeId from = kInvalidNavNode;
    NavNodeId to = kInvalidNavNode;
    real_t extra_cost = 0;
};

enum class MoveStatus { Idle, Moving, Arrived, Blocked, Unreachable };

// Abstract graph interface for global pathfinding (road graphs, weighted grids).
class NavGraph {
public:
    virtual ~NavGraph() = default;

    virtual int get_node_count() const = 0;
    virtual Vec2 get_node_position(NavNodeId id) const = 0;
    virtual void get_neighbors(NavNodeId id, std::vector<NavEdge>& out) const = 0;
    virtual NavNodeId find_nearest_node(Vec2 position) const = 0;
    // Connected-component ID for fast unreachability checks; < 0 if unknown.
    virtual int get_component_id(NavNodeId id) const {
        (void)id;
        return -1;
    }
    virtual real_t estimate_cost(NavNodeId from, NavNodeId to) const;
};

// Sparse node-and-edge graph for roads, intersections, and waypoint networks.
class RoadGraph : public NavGraph {
public:
    NavNodeId add_node(Vec2 position);
    // Adds a directed edge. With cost == -1, uses Euclidean distance between nodes.
    void add_edge(NavNodeId from, NavNodeId to, real_t cost = -1);
    void add_bidirectional_edge(NavNodeId a, NavNodeId b, real_t cost = -1);
    bool has_edge(NavNodeId from, NavNodeId to) const;
    void rebuild_components();
    void clear();

    int get_node_count() const override { return static_cast<int>(positions_.size()); }
    Vec2 get_node_position(NavNodeId id) const override;
    void get_neighbors(NavNodeId id, std::vector<NavEdge>& out) const override;
    NavNodeId find_nearest_node(Vec2 position) const override;
    int get_component_id(NavNodeId id) const override;

    const std::vector<NavEdge>& edges_from(NavNodeId id) const;

private:
    bool valid_id(NavNodeId id) const { return id >= 0 && id < get_node_count(); }

    std::vector<Vec2> positions_;
    std::vector<std::vector<NavEdge>> adjacency_;
    std::vector<int> components_;
    bool components_dirty_ = true;
};

// Scene node exposing a NavGraph to controllers in the same SceneTree.
class NavMap : public Node {
public:
    explicit NavMap(std::string name = "NavMap") : Node(std::move(name)) { add_to_group("nav_maps"); }

    virtual const NavGraph* get_nav_graph() const = 0;
};

const NavGraph* find_nav_graph(const SceneTree* tree);

// Plans a shortest path on `graph` from `start` to `goal` using A*.
NavPath find_path(const NavGraph& graph, NavNodeId start, NavNodeId goal,
                  const std::vector<NavEdgePenalty>& penalties = {});

// Tuning parameters for continuous turn-then-drive path following.
struct PathFollowConfig {
    real_t waypoint_radius = 8.0f;
    real_t arrival_radius = 10.0f;
    real_t slow_radius = 28.0f;
    real_t pivot_angle = 0.35f;
    real_t turn_gain = 4.0f;
    double stuck_timeout = 0.70;
    real_t progress_epsilon = 4.0f;
};

// Normalized steering command matching Vehicle::steer().
struct SteeringCommand {
    real_t turn = 0;
    real_t drive = 0;
};

// Follows a NavPath waypoint-by-waypoint and detects stalled progress.
class PathFollower {
public:
    explicit PathFollower(PathFollowConfig config = {}) : config_(config) {}

    void set_path(const NavPath& path, Vec2 current_position);
    void set_direct_target(Vec2 target);
    // Goes on from the end of the path to `target`.
    void extend_path(Vec2 target);
    void clear();
    void mark_blocked() {
        if (status_ == MoveStatus::Moving) status_ = MoveStatus::Blocked;
    }

    SteeringCommand step(Vec2 position, real_t heading, double delta, bool yield_throttle = false);

    MoveStatus get_status() const { return status_; }
    const NavPath& get_path() const { return path_; }
    int get_current_waypoint_index() const { return static_cast<int>(waypoint_index_); }
    NavNodeId get_blocked_from_node() const;
    NavNodeId get_blocked_to_node() const;

    // Rollback state; the config is fixed.
    void save_state(StateBuffer& out) const {
        out.put_vector(path_.nodes);
        out.put_vector(path_.waypoints);
        out.put(path_.reachable);
        out.put(status_);
        out.put(waypoint_index_);
        out.put(best_dist_);
        out.put(no_progress_time_);
    }
    void load_state(StateBuffer& in) {
        in.get_vector(path_.nodes);
        in.get_vector(path_.waypoints);
        in.get(path_.reachable);
        in.get(status_);
        in.get(waypoint_index_);
        in.get(best_dist_);
        in.get(no_progress_time_);
    }

    PathFollowConfig& config() { return config_; }
    const PathFollowConfig& config() const { return config_; }

private:
    void reset_progress(Vec2 position);

    PathFollowConfig config_;
    NavPath path_;
    MoveStatus status_ = MoveStatus::Idle;
    size_t waypoint_index_ = 0;
    real_t best_dist_ = 0;
    double no_progress_time_ = 0;
};

}  // namespace pocket

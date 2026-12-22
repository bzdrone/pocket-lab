#include "features/navigation.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>
#include <utility>

#include "engine/scene_tree.h"

namespace pocket {

namespace {

constexpr real_t kPi = 3.14159265f;

struct QueueEntry {
    real_t f = 0;
    real_t g = 0;
    NavNodeId node = kInvalidNavNode;
};

struct QueueCompare {
    bool operator()(const QueueEntry& a, const QueueEntry& b) const {
        if (a.f != b.f) return a.f > b.f;
        return a.node > b.node;
    }
};

}  // namespace

real_t NavGraph::estimate_cost(NavNodeId from, NavNodeId to) const {
    return (get_node_position(to) - get_node_position(from)).length();
}

NavNodeId RoadGraph::add_node(Vec2 position) {
    const NavNodeId id = get_node_count();
    positions_.push_back(position);
    adjacency_.emplace_back();
    components_dirty_ = true;
    return id;
}

void RoadGraph::add_edge(NavNodeId from, NavNodeId to, real_t cost) {
    if (!valid_id(from) || !valid_id(to) || from == to) return;
    real_t edge_cost = cost;
    if (edge_cost == -1.0f) {
        edge_cost = (positions_[static_cast<size_t>(to)] - positions_[static_cast<size_t>(from)]).length();
    } else if (!std::isfinite(edge_cost) || edge_cost < 0.0f) {
        return;
    }
    adjacency_[static_cast<size_t>(from)].push_back(NavEdge{to, edge_cost});
    components_dirty_ = true;
}

void RoadGraph::add_bidirectional_edge(NavNodeId a, NavNodeId b, real_t cost) {
    add_edge(a, b, cost);
    add_edge(b, a, cost);
}

bool RoadGraph::has_edge(NavNodeId from, NavNodeId to) const {
    if (!valid_id(from) || !valid_id(to)) return false;
    for (const NavEdge& edge : adjacency_[static_cast<size_t>(from)]) {
        if (edge.to == to) return true;
    }
    return false;
}

void RoadGraph::rebuild_components() {
    const int n = get_node_count();
    components_.assign(static_cast<size_t>(n), -1);
    if (n == 0) {
        components_dirty_ = false;
        return;
    }

    // Build undirected view so weakly connected components are safe for directed graphs too.
    std::vector<std::vector<NavNodeId>> undirected(static_cast<size_t>(n));
    for (int u = 0; u < n; ++u) {
        for (const NavEdge& edge : adjacency_[static_cast<size_t>(u)]) {
            if (!valid_id(edge.to)) continue;
            undirected[static_cast<size_t>(u)].push_back(edge.to);
            undirected[static_cast<size_t>(edge.to)].push_back(u);
        }
    }

    std::queue<NavNodeId> q;
    int component = 0;
    for (int start = 0; start < n; ++start) {
        if (components_[static_cast<size_t>(start)] != -1) continue;
        components_[static_cast<size_t>(start)] = component;
        q.push(start);
        while (!q.empty()) {
            const NavNodeId u = q.front();
            q.pop();
            for (NavNodeId v : undirected[static_cast<size_t>(u)]) {
                if (components_[static_cast<size_t>(v)] == -1) {
                    components_[static_cast<size_t>(v)] = component;
                    q.push(v);
                }
            }
        }
        ++component;
    }
    components_dirty_ = false;
}

void RoadGraph::clear() {
    positions_.clear();
    adjacency_.clear();
    components_.clear();
    components_dirty_ = true;
}

Vec2 RoadGraph::get_node_position(NavNodeId id) const {
    if (!valid_id(id)) return {};
    return positions_[static_cast<size_t>(id)];
}

void RoadGraph::get_neighbors(NavNodeId id, std::vector<NavEdge>& out) const {
    out.clear();
    if (!valid_id(id)) return;
    out = adjacency_[static_cast<size_t>(id)];
}

NavNodeId RoadGraph::find_nearest_node(Vec2 position) const {
    const int n = get_node_count();
    if (n == 0) return kInvalidNavNode;
    NavNodeId best = 0;
    real_t best_dist2 = std::numeric_limits<real_t>::infinity();
    for (int i = 0; i < n; ++i) {
        const Vec2 d = positions_[static_cast<size_t>(i)] - position;
        const real_t dist2 = d.dot(d);
        if (dist2 < best_dist2) {
            best_dist2 = dist2;
            best = i;
        }
    }
    return best;
}

int RoadGraph::get_component_id(NavNodeId id) const {
    if (components_dirty_ || !valid_id(id)) return -1;
    return components_[static_cast<size_t>(id)];
}

const std::vector<NavEdge>& RoadGraph::edges_from(NavNodeId id) const {
    static const std::vector<NavEdge> kEmpty;
    if (!valid_id(id)) return kEmpty;
    return adjacency_[static_cast<size_t>(id)];
}

const NavGraph* find_nav_graph(const SceneTree* tree) {
    if (!tree) return nullptr;
    for (Node* n : tree->get_nodes_in_group("nav_maps")) {
        if (const NavGraph* g = static_cast<const NavMap*>(n)->get_nav_graph()) return g;
    }
    return nullptr;
}

NavPath find_path(const NavGraph& graph, NavNodeId start, NavNodeId goal,
                  const std::vector<NavEdgePenalty>& penalties) {
    NavPath result;
    const int n = graph.get_node_count();
    if (start < 0 || start >= n || goal < 0 || goal >= n) return result;

    if (start == goal) {
        result.nodes.push_back(start);
        result.waypoints.push_back(graph.get_node_position(start));
        result.reachable = true;
        return result;
    }

    const int start_comp = graph.get_component_id(start);
    const int goal_comp = graph.get_component_id(goal);
    if (start_comp >= 0 && goal_comp >= 0 && start_comp != goal_comp) {
        return result;
    }

    const real_t inf = std::numeric_limits<real_t>::infinity();
    std::vector<real_t> cost_so_far(static_cast<size_t>(n), inf);
    std::vector<NavNodeId> came_from(static_cast<size_t>(n), kInvalidNavNode);
    std::priority_queue<QueueEntry, std::vector<QueueEntry>, QueueCompare> frontier;
    std::vector<NavEdge> neighbors;

    cost_so_far[static_cast<size_t>(start)] = 0.0f;
    came_from[static_cast<size_t>(start)] = start;
    frontier.push(QueueEntry{graph.estimate_cost(start, goal), 0.0f, start});

    while (!frontier.empty()) {
        const QueueEntry entry = frontier.top();
        frontier.pop();
        const NavNodeId current = entry.node;

        if (entry.g > cost_so_far[static_cast<size_t>(current)]) continue;
        if (current == goal) break;

        graph.get_neighbors(current, neighbors);
        for (const NavEdge& edge : neighbors) {
            if (edge.to < 0 || edge.to >= n || !std::isfinite(edge.cost) || edge.cost < 0.0f) continue;

            real_t extra = 0.0f;
            bool blocked = false;
            for (const NavEdgePenalty& p : penalties) {
                if (p.from == current && p.to == edge.to) {
                    if (std::isinf(p.extra_cost) && p.extra_cost > 0.0f) {
                        blocked = true;
                        break;
                    }
                    if (std::isfinite(p.extra_cost) && p.extra_cost > 0.0f) {
                        extra += p.extra_cost;
                    }
                }
            }
            if (blocked) continue;

            const real_t new_cost = cost_so_far[static_cast<size_t>(current)] + edge.cost + extra;
            if (new_cost < cost_so_far[static_cast<size_t>(edge.to)]) {
                cost_so_far[static_cast<size_t>(edge.to)] = new_cost;
                came_from[static_cast<size_t>(edge.to)] = current;
                const real_t priority = new_cost + graph.estimate_cost(edge.to, goal);
                frontier.push(QueueEntry{priority, new_cost, edge.to});
            }
        }
    }

    if (came_from[static_cast<size_t>(goal)] == kInvalidNavNode) return result;

    NavNodeId current = goal;
    while (current != start) {
        result.nodes.push_back(current);
        current = came_from[static_cast<size_t>(current)];
    }
    result.nodes.push_back(start);
    std::reverse(result.nodes.begin(), result.nodes.end());

    result.waypoints.reserve(result.nodes.size());
    for (NavNodeId id : result.nodes) {
        result.waypoints.push_back(graph.get_node_position(id));
    }
    result.reachable = true;
    return result;
}

void PathFollower::set_path(const NavPath& path, Vec2 current_position) {
    if (!path.reachable || path.waypoints.empty()) {
        path_ = {};
        waypoint_index_ = 0;
        status_ = MoveStatus::Unreachable;
        best_dist_ = 0;
        no_progress_time_ = 0;
        return;
    }

    path_ = path;
    waypoint_index_ = 0;
    status_ = MoveStatus::Moving;

    if (path_.waypoints.size() >= 2) {
        const Vec2 a = path_.waypoints[0];
        const Vec2 b = path_.waypoints[1];
        if ((a - current_position).length() <= config_.waypoint_radius) {
            waypoint_index_ = 1;
        } else {
            const Vec2 ab = b - a;
            const real_t len2 = ab.dot(ab);
            if (len2 > 1e-4f) {
                const real_t t = (current_position - a).dot(ab) / len2;
                if (t >= -0.05f && t <= 1.0f) {
                    const Vec2 proj = a + ab * std::clamp(t, 0.0f, 1.0f);
                    if ((current_position - proj).length() <= config_.waypoint_radius * 1.5f) {
                        waypoint_index_ = 1;
                    }
                }
            }
        }
    }

    reset_progress(current_position);
}

void PathFollower::set_direct_target(Vec2 target) {
    path_.nodes.clear();
    path_.waypoints = {target};
    path_.reachable = true;
    waypoint_index_ = 0;
    status_ = MoveStatus::Moving;
    best_dist_ = std::numeric_limits<real_t>::infinity();
    no_progress_time_ = 0;
}

void PathFollower::extend_path(Vec2 target) {
    if (status_ == MoveStatus::Moving) path_.waypoints.push_back(target);
}

void PathFollower::clear() {
    path_ = {};
    waypoint_index_ = 0;
    status_ = MoveStatus::Idle;
    best_dist_ = 0;
    no_progress_time_ = 0;
}

void PathFollower::reset_progress(Vec2 position) {
    if (waypoint_index_ < path_.waypoints.size()) {
        best_dist_ = (path_.waypoints[waypoint_index_] - position).length();
    } else {
        best_dist_ = 0;
    }
    no_progress_time_ = 0;
}

SteeringCommand PathFollower::step(Vec2 position, real_t heading, double delta, bool yield_throttle) {
    if (status_ != MoveStatus::Moving || path_.waypoints.empty()) return {};

    while (waypoint_index_ + 1 < path_.waypoints.size() &&
           (path_.waypoints[waypoint_index_] - position).length() <= config_.waypoint_radius) {
        ++waypoint_index_;
        reset_progress(position);
    }

    const bool is_final = (waypoint_index_ + 1 == path_.waypoints.size());
    const Vec2 to = path_.waypoints[waypoint_index_] - position;
    const real_t dist = to.length();

    if (is_final && dist <= config_.arrival_radius) {
        status_ = MoveStatus::Arrived;
        return {};
    }

    const real_t desired = std::atan2(to.y, to.x);
    const real_t diff = std::remainder(desired - heading, 2 * kPi);
    const real_t turn = std::clamp(diff * config_.turn_gain, -1.0f, 1.0f);

    if (std::fabs(diff) > config_.pivot_angle) {
        return {turn, 0.0f};
    }

    if (dist < best_dist_ - config_.progress_epsilon) {
        best_dist_ = dist;
        no_progress_time_ = 0;
    } else {
        no_progress_time_ += delta;
        if (no_progress_time_ >= config_.stuck_timeout) {
            status_ = MoveStatus::Blocked;
            return {};
        }
    }

    if (yield_throttle) return {turn, 0.0f};

    real_t drive = 1.0f;
    if (is_final && config_.slow_radius > 0.0f && dist < config_.slow_radius) {
        drive = std::clamp(dist / config_.slow_radius, 0.35f, 1.0f);
    }
    return {turn, drive};
}

NavNodeId PathFollower::get_blocked_from_node() const {
    if (path_.nodes.size() < 2) return kInvalidNavNode;
    if (waypoint_index_ > 0 && waypoint_index_ < path_.nodes.size()) {
        return path_.nodes[waypoint_index_ - 1];
    }
    if (waypoint_index_ == 0) return path_.nodes[0];
    return kInvalidNavNode;
}

NavNodeId PathFollower::get_blocked_to_node() const {
    if (path_.nodes.size() < 2) return kInvalidNavNode;
    if (waypoint_index_ > 0 && waypoint_index_ < path_.nodes.size()) {
        return path_.nodes[waypoint_index_];
    }
    if (waypoint_index_ == 0) return path_.nodes[1];
    return kInvalidNavNode;
}

}  // namespace pocket

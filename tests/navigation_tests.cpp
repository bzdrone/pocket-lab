// Unit tests for shared graph pathfinding (RoadGraph, A*) and PathFollower.

#include <cmath>
#include <cstdio>
#include <limits>
#include <vector>

#include "features/navigation.h"

using namespace pocket;

namespace {

int g_failures = 0;

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
            ++g_failures;                                                    \
        }                                                                    \
    } while (0)

bool near(double a, double b, double eps = 1e-3) { return std::fabs(a - b) < eps; }

RoadGraph make_grid_graph(int cols, int rows, real_t spacing) {
    RoadGraph g;
    for (int r = 0; r < rows; ++r) {
        for (int c = 0; c < cols; ++c) {
            g.add_node({static_cast<real_t>(c) * spacing, static_cast<real_t>(r) * spacing});
        }
    }
    for (int r = 0; r < rows; ++r) {
        for (int c = 0; c < cols; ++c) {
            const NavNodeId id = r * cols + c;
            if (c + 1 < cols) g.add_bidirectional_edge(id, id + 1);
            if (r + 1 < rows) g.add_bidirectional_edge(id, id + cols);
        }
    }
    g.rebuild_components();
    return g;
}

void test_road_graph_and_astar_shortest_path() {
    RoadGraph g = make_grid_graph(3, 3, 100.0f);
    const NavPath path = find_path(g, 0, 8);
    CHECK(path.reachable);
    CHECK(path.nodes.size() == 5);
    CHECK(path.nodes.front() == 0);
    CHECK(path.nodes.back() == 8);
    CHECK(path.waypoints.size() == 5);

    // Same start and goal returns a single-node reachable path.
    const NavPath trivial = find_path(g, 4, 4);
    CHECK(trivial.reachable);
    CHECK(trivial.nodes.size() == 1);
    CHECK(trivial.nodes[0] == 4);

    // Invalid node IDs return unreachable.
    CHECK(!find_path(g, -1, 4).reachable);
    CHECK(!find_path(g, 0, 99).reachable);

    // Deterministic tie-breaking on repeated runs.
    const NavPath repeat = find_path(g, 0, 8);
    CHECK(repeat.nodes == path.nodes);
}

void test_weighted_edges_and_edge_penalties() {
    RoadGraph g;
    const NavNodeId a = g.add_node({0, 0});
    const NavNodeId b = g.add_node({100, 0});
    const NavNodeId c = g.add_node({50, 100});
    g.add_edge(a, b, 500.0f);  // costly direct route
    g.add_edge(a, c, 100.0f);
    g.add_edge(c, b, 100.0f);
    g.rebuild_components();

    const NavPath weighted = find_path(g, a, b);
    CHECK(weighted.reachable);
    CHECK(weighted.nodes == (std::vector<NavNodeId>{a, c, b}));

    // Penalty forces detour around congested edge.
    RoadGraph grid = make_grid_graph(3, 2, 100.0f);
    const std::vector<NavEdgePenalty> penalties = {{0, 1, 500.0f}};
    const NavPath detoured = find_path(grid, 0, 2, penalties);
    CHECK(detoured.reachable);
    CHECK(detoured.nodes.size() >= 4);
    bool used_0_to_1 = false;
    for (size_t i = 0; i + 1 < detoured.nodes.size(); ++i) {
        if (detoured.nodes[i] == 0 && detoured.nodes[i + 1] == 1) used_0_to_1 = true;
    }
    CHECK(!used_0_to_1);

    // Infinite penalty blocks the edge cleanly.
    const std::vector<NavEdgePenalty> blocked = {
        {a, b, std::numeric_limits<real_t>::infinity()},
        {a, c, std::numeric_limits<real_t>::infinity()},
    };
    CHECK(!find_path(g, a, b, blocked).reachable);
}

void test_disconnected_components_fail_fast() {
    RoadGraph g;
    const NavNodeId a = g.add_node({0, 0});
    const NavNodeId b = g.add_node({100, 0});
    const NavNodeId c = g.add_node({400, 0});
    const NavNodeId d = g.add_node({500, 0});
    g.add_bidirectional_edge(a, b);
    g.add_bidirectional_edge(c, d);
    g.rebuild_components();

    CHECK(g.get_component_id(a) == g.get_component_id(b));
    CHECK(g.get_component_id(a) != g.get_component_id(c));
    CHECK(!find_path(g, a, d).reachable);
    CHECK(find_path(g, c, d).reachable);
}

void test_path_follower_mid_segment_pivot_cornering_and_arrival() {
    PathFollower follower;
    NavPath path;
    path.nodes = {0, 1, 2};
    path.waypoints = {{0, 0}, {100, 0}, {100, 100}};
    path.reachable = true;

    // Starting mid-segment along 0 -> 1 skips waypoint 0 without U-turning.
    follower.set_path(path, {40, 2});
    CHECK(follower.get_status() == MoveStatus::Moving);
    CHECK(follower.get_current_waypoint_index() == 1);

    // Facing south (pi/2) while waypoint 1 is east (0): pivots in place without timing out.
    const real_t dt = 1.0f / 60.0f;
    for (int i = 0; i < 90; ++i) {
        const SteeringCommand cmd = follower.step({40, 2}, 1.5707963f, dt);
        CHECK(cmd.turn < 0.0f);
        CHECK(near(cmd.drive, 0.0f));
        CHECK(follower.get_status() == MoveStatus::Moving);
    }

    // Driving east to corner (100, 0) advances to waypoint 2, then arrives at (100, 100).
    Vec2 pos{40, 2};
    real_t heading = 0.0f;
    bool slowed_near_goal = false;
    for (int tick = 0; tick < 300 && follower.get_status() == MoveStatus::Moving; ++tick) {
        const SteeringCommand cmd = follower.step(pos, heading, dt);
        heading += cmd.turn * 4.0f * dt;
        pos += Vec2{std::cos(heading), std::sin(heading)} * (cmd.drive * 120.0f * dt);
        if (follower.get_current_waypoint_index() == 2 && cmd.drive > 0.0f && cmd.drive < 0.99f) {
            slowed_near_goal = true;
        }
    }
    CHECK(slowed_near_goal);
    CHECK(follower.get_status() == MoveStatus::Arrived);
    CHECK((pos - Vec2{100, 100}).length() <= follower.config().arrival_radius + 1.0f);
}

void test_path_follower_detects_blocked_progress() {
    PathFollower follower;
    NavPath path;
    path.nodes = {3, 7};
    path.waypoints = {{0, 0}, {160, 0}};
    path.reachable = true;

    follower.set_path(path, {0, 0});
    const real_t dt = 1.0f / 60.0f;
    for (int i = 0; i < 60 && follower.get_status() == MoveStatus::Moving; ++i) {
        follower.step({0, 0}, 0.0f, dt);
    }
    CHECK(follower.get_status() == MoveStatus::Blocked);
    CHECK(follower.get_blocked_from_node() == 3);
    CHECK(follower.get_blocked_to_node() == 7);
}

}  // namespace

int main() {
    test_road_graph_and_astar_shortest_path();
    test_weighted_edges_and_edge_penalties();
    test_disconnected_components_fail_fast();
    test_path_follower_mid_segment_pivot_cornering_and_arrival();
    test_path_follower_detects_blocked_progress();

    if (g_failures > 0) {
        std::printf("%d navigation test failure(s)\n", g_failures);
        return 1;
    }
    std::printf("all navigation tests passed\n");
    return 0;
}

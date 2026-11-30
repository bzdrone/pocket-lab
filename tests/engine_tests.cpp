// Engine tests. No framework: each CHECK records a failure and the
// program exits non-zero if any failed (works in release builds too).

#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "engine/node2d.h"
#include "engine/platform_headless.h"
#include "engine/scene_tree.h"
#include "engine/signal.h"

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

bool near(double a, double b, double eps = 1e-4) { return std::fabs(a - b) < eps; }

// A node that records its callbacks into a shared log.
class Probe : public Node {
public:
    Probe(std::string name, std::vector<std::string>* log) : Node(std::move(name)), log_(log) {}
    int physics_calls = 0;
    int process_calls = 0;

protected:
    void _enter_tree() override { log_->push_back("enter " + get_name()); }
    void _ready() override { log_->push_back("ready " + get_name()); }
    void _exit_tree() override { log_->push_back("exit " + get_name()); }
    void _physics_process(double) override {
        ++physics_calls;
        log_->push_back("physics " + get_name());
    }
    void _process(double) override {
        ++process_calls;
        log_->push_back("process " + get_name());
    }

private:
    std::vector<std::string>* log_;
};

using Log = std::vector<std::string>;

void test_lifecycle_order() {
    Log log;  // outlives the tree, which logs exits when destroyed
    SceneTree tree;
    auto a = std::make_unique<Probe>("A", &log);
    a->add_child(std::make_unique<Probe>("B", &log));
    a->get_child(0)->add_child(std::make_unique<Probe>("C", &log));
    tree.get_root()->add_child(std::move(a));

    CHECK((log == Log{"enter A", "enter B", "enter C", "ready C", "ready B", "ready A"}));

    log.clear();
    tree.step_physics();
    CHECK((log == Log{"physics A", "physics B", "physics C"}));

    log.clear();
    auto removed = tree.get_root()->remove_child(tree.get_root()->get_node("A"));
    CHECK((log == Log{"exit C", "exit B", "exit A"}));
    CHECK(!removed->is_inside_tree());

    // _ready runs only once per node, even when it re-enters a tree.
    log.clear();
    tree.get_root()->add_child(std::move(removed));
    CHECK((log == Log{"enter A", "enter B", "enter C"}));
}

void test_get_node_paths() {
    SceneTree tree;
    Node* main = tree.get_root()->add_child<Node>("Main");
    Node* player = main->add_child<Node>("Player");
    Node* gun = player->add_child<Node>("Gun");
    Node* hud = main->add_child<Node>("HUD");

    CHECK(main->get_node("Player/Gun") == gun);
    CHECK(gun->get_node("..") == player);
    CHECK(gun->get_node("../../HUD") == hud);
    CHECK(gun->get_node("/root/Main/HUD") == hud);
    CHECK(gun->get_node("/Main") == nullptr);
    CHECK(main->get_node("Missing") == nullptr);
    CHECK(main->get_node(".") == main);
}

void test_groups() {
    SceneTree tree;
    Node* a = tree.get_root()->add_child<Node>("A");
    Node* b = a->add_child<Node>("B");
    Node* c = tree.get_root()->add_child<Node>("C");
    c->add_to_group("players");
    b->add_to_group("players");
    b->add_to_group("players");  // adding twice is harmless

    auto players = tree.get_nodes_in_group("players");
    CHECK(players.size() == 2);
    CHECK(players.size() == 2 && players[0] == b && players[1] == c);  // tree order

    b->remove_from_group("players");
    CHECK(!b->is_in_group("players"));
    CHECK(tree.get_nodes_in_group("players").size() == 1);
}

// Frees a sibling during processing, which must wait for the flush.
class Freer : public Node {
public:
    Freer() : Node("Freer") {}
    Node* target = nullptr;
    bool target_alive_after_queue = false;

protected:
    void _physics_process(double) override {
        if (target) {
            target->queue_free();
            target_alive_after_queue = target->is_inside_tree();
            target = nullptr;
        }
    }
};

void test_queue_free() {
    Log log;  // outlives the tree, which logs exits when destroyed
    SceneTree tree;
    auto* freer = tree.get_root()->add_child<Freer>();
    auto* victim = tree.get_root()->add_child<Probe>("Victim", &log);
    victim->add_child(std::make_unique<Probe>("Child", &log));
    freer->target = victim;

    log.clear();
    tree.step_physics();
    CHECK(freer->target_alive_after_queue);
    CHECK(tree.get_root()->get_node("Victim") == nullptr);
    // Victim still got its own physics call this tick, then left the tree.
    CHECK((log == Log{"physics Victim", "physics Child", "exit Child", "exit Victim"}));

    // Queuing a parent and its child in the same tick frees each once.
    Node* parent = tree.get_root()->add_child<Node>("P");
    Node* child = parent->add_child<Node>("C");
    child->queue_free();
    parent->queue_free();
    child->queue_free();  // already queued: ignored
    tree.step_physics();
    CHECK(tree.get_root()->get_node("P") == nullptr);

    // The root cannot be freed.
    tree.get_root()->queue_free();
    CHECK(!tree.get_root()->is_queued_for_deletion());
}

void test_signals() {
    Signal<int> hit;
    int total = 0;
    int calls = 0;
    int id = hit.connect([&](int damage) { total += damage; ++calls; });
    hit.connect([&](int) { ++calls; });
    hit.emit(5);
    CHECK(total == 5 && calls == 2);

    hit.disconnect(id);
    CHECK(!hit.is_connected(id));
    hit.emit(7);
    CHECK(total == 5 && calls == 3);
    CHECK(hit.connection_count() == 1);

    // Disconnecting during emit takes effect from the next emit.
    Signal<> ping;
    int pings = 0;
    int self = 0;
    self = ping.connect([&] { ++pings; ping.disconnect(self); });
    ping.emit();
    ping.emit();
    CHECK(pings == 1);
}

void test_fixed_tick() {
    Log log;
    SceneTree tree;  // 60 Hz
    auto* probe = tree.get_root()->add_child<Probe>("P", &log);

    CHECK(tree.advance(1.0 / 60.0) == 1);
    CHECK(tree.advance(1.0 / 120.0) == 0);
    CHECK(near(tree.get_physics_interpolation_fraction(), 0.5));
    CHECK(tree.advance(1.0 / 120.0) == 1);
    CHECK(tree.get_physics_tick() == 2);
    CHECK(probe->physics_calls == 2 && probe->process_calls == 3);

    // One second at a 30 fps frame rate is still 60 ticks.
    SceneTree t2;
    int ticks = 0;
    for (int i = 0; i < 30; ++i) ticks += t2.advance(1.0 / 30.0);
    CHECK(ticks == 60);

    // A long stall runs at most max_physics_steps_per_frame and drops the rest.
    SceneTree t3;
    CHECK(t3.advance(1.0) == 8);
    CHECK(t3.advance(0.0) == 0);
}

void test_input() {
    SceneTree tree;
    Input& in = tree.input();
    in.press("jump");
    CHECK(in.is_action_just_pressed("jump"));
    tree.step_physics();
    CHECK(in.is_action_pressed("jump"));
    CHECK(!in.is_action_just_pressed("jump"));
    in.release("jump");
    CHECK(in.is_action_just_released("jump"));

    in.set_action_strength("move_right", 1);
    in.set_action_strength("move_left", 0.25f);
    CHECK(near(in.get_axis("move_left", "move_right"), 0.75));
    CHECK(near(in.get_action_strength("unknown"), 0));
}

void test_node2d_transforms() {
    SceneTree tree;
    auto* parent = tree.get_root()->add_child<Node2D>("Parent");
    auto* plain = parent->add_child<Node>("Plain");  // non-2D in between
    auto* child = plain->add_child<Node2D>("Child");

    parent->position = {100, 50};
    parent->rotation = static_cast<real_t>(M_PI / 2);  // quarter turn
    parent->scale = {2, 2};
    child->position = {10, 0};

    Vec2 g = child->get_global_position();
    CHECK(near(g.x, 100) && near(g.y, 70));
}

void test_headless_run() {
    Log log;  // outlives the tree, which logs exits when destroyed
    SceneTree tree;
    auto* probe = tree.get_root()->add_child<Probe>("P", &log);
    HeadlessPlatform platform(10);
    platform.script_input(3, "jump", 1);
    run(platform, tree);
    CHECK(tree.get_frame() == 10);
    CHECK(tree.get_physics_tick() == 10);
    CHECK(probe->process_calls == 10);
    CHECK(tree.input().is_action_pressed("jump"));
}

}  // namespace

int main() {
    test_lifecycle_order();
    test_get_node_paths();
    test_groups();
    test_queue_free();
    test_signals();
    test_fixed_tick();
    test_input();
    test_node2d_transforms();
    test_headless_run();
    if (g_failures == 0) {
        std::printf("all engine tests passed\n");
        return 0;
    }
    std::printf("%d check(s) failed\n", g_failures);
    return 1;
}

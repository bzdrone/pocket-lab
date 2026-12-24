// Engine tests. No framework: each CHECK records a failure and the
// program exits non-zero if any failed (works in release builds too).

#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <numbers>
#include <string>
#include <vector>

#include "engine/audio.h"
#include "engine/camera_2d.h"
#include "engine/canvas.h"
#include "engine/input_prompts.h"
#include "engine/node2d.h"
#include "engine/physics/area_2d.h"
#include "engine/physics/character_body_2d.h"
#include "engine/physics/collision_shape_2d.h"
#include "engine/physics/shape_2d.h"
#include "engine/platform_headless.h"
#include "engine/scene_file.h"
#include "engine/value.h"
#include "engine/scene_tree.h"
#include "engine/signal.h"
#include "engine/sprite_2d.h"
#include "platform/window_tile.h"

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
    parent->rotation = std::numbers::pi_v<real_t> / 2;  // quarter turn
    parent->scale = {2, 2};
    child->position = {10, 0};

    Vec2 g = child->get_global_position();
    CHECK(near(g.x, 100) && near(g.y, 70));
}

// --- Physics ---------------------------------------------------------

void test_shape_overlaps() {
    Contact c;
    auto box = Shape2D::rectangle({10, 10});
    auto ball = Shape2D::circle(5);

    // Rectangles: A just above B, overlapping by 2 vertically.
    CHECK(collide_shapes(box, {0, -8}, box, {0, 0}, &c));
    CHECK(near(c.normal.x, 0) && near(c.normal.y, -1) && near(c.depth, 2));
    CHECK(!collide_shapes(box, {0, -10}, box, {0, 0}, &c));  // touching only

    // Circles.
    CHECK(collide_shapes(ball, {7, 0}, ball, {0, 0}, &c));
    CHECK(near(c.normal.x, 1) && near(c.depth, 3));

    // Circle beside a rectangle, then circle centre inside it.
    CHECK(collide_shapes(ball, {-8, 0}, box, {0, 0}, &c));
    CHECK(near(c.normal.x, -1) && near(c.depth, 2));
    CHECK(collide_shapes(ball, {0, -4}, box, {0, 0}, &c));
    CHECK(near(c.normal.y, -1) && near(c.depth, 6));

    // Rectangle against circle: the normal flips.
    CHECK(collide_shapes(box, {0, 0}, ball, {-8, 0}, &c));
    CHECK(near(c.normal.x, 1) && near(c.depth, 2));
}

StaticBody2D* add_wall(Node* parent, Vec2 center, Vec2 size, bool one_way = false) {
    auto* wall = parent->add_child<StaticBody2D>("Wall");
    wall->position = center;
    auto* shape = wall->add_child<CollisionShape2D>(Shape2D::rectangle(size));
    shape->one_way_collision = one_way;
    return wall;
}

// A body that falls under gravity (when `gravity` is set). If `push` is
// set, its velocity is reset to it every tick, like a held key.
class Faller : public CharacterBody2D {
public:
    explicit Faller(Shape2D shape) : CharacterBody2D("Faller") {
        add_child<CollisionShape2D>(shape);
    }
    bool gravity = true;
    Vec2 push{};

protected:
    void _physics_process(double delta) override {
        if (gravity) velocity += get_gravity() * static_cast<real_t>(delta);
        if (push != Vec2{}) velocity = push;
        move_and_slide();
    }
};

void run_ticks(SceneTree& tree, int n) {
    for (int i = 0; i < n; ++i) tree.step_physics();
}

void test_move_and_slide_lands() {
    SceneTree tree;
    add_wall(tree.get_root(), {0, 100}, {200, 20});  // top at y = 90
    auto* body = tree.get_root()->add_child<Faller>(Shape2D::rectangle({10, 10}));
    body->position = {0, 0};
    run_ticks(tree, 120);
    CHECK(body->is_on_floor());
    CHECK(near(body->position.y, 85, 0.05));
    CHECK(near(body->velocity.y, 0, 1e-3));
    CHECK(body->get_floor_normal().y < -0.99f);
}

void test_move_and_slide_wall() {
    SceneTree tree;
    add_wall(tree.get_root(), {50, 0}, {10, 400});  // left face at x = 45
    auto* body = tree.get_root()->add_child<Faller>(Shape2D::rectangle({10, 10}));
    body->gravity = false;
    body->push = {200, 50};
    run_ticks(tree, 30);
    CHECK(near(body->position.x, 40, 0.05));  // stopped at the wall
    CHECK(body->position.y > 20);             // still sliding down it
    CHECK(body->is_on_wall());
    CHECK(!body->is_on_floor());
}

void test_one_way_platform() {
    SceneTree tree;
    add_wall(tree.get_root(), {0, 0}, {100, 4}, true);  // plank, top at y = -2
    auto* body = tree.get_root()->add_child<Faller>(Shape2D::rectangle({10, 10}));
    body->position = {0, 40};
    body->velocity = {0, -400};  // jumping up through it
    bool passed_above = false;
    for (int i = 0; i < 120; ++i) {
        tree.step_physics();
        if (body->position.y < -10) passed_above = true;
    }
    CHECK(passed_above);
    CHECK(body->is_on_floor());
    CHECK(near(body->position.y, -7, 0.05));  // resting on top
}

void test_floating_mode() {
    SceneTree tree;
    add_wall(tree.get_root(), {0, 50}, {200, 20});
    auto* body = tree.get_root()->add_child<Faller>(Shape2D::circle(5));
    body->motion_mode = CharacterBody2D::MotionMode::Floating;
    body->gravity = false;
    body->push = {0, 100};
    run_ticks(tree, 60);
    CHECK(!body->is_on_floor());
    CHECK(body->is_on_wall());
    CHECK(near(body->position.y, 35, 0.05));
}

void test_layers_and_masks() {
    SceneTree tree;
    auto* wall = add_wall(tree.get_root(), {0, 100}, {200, 20});
    wall->collision_layer = 1u << 4;  // a layer the body doesn't look for
    auto* body = tree.get_root()->add_child<Faller>(Shape2D::rectangle({10, 10}));
    run_ticks(tree, 120);
    CHECK(body->position.y > 120);  // fell through
    CHECK(!body->is_on_floor());

    body->set_collision_mask_value(5, true);
    CHECK(body->can_collide_with(*wall));
}

void test_area_signals() {
    SceneTree tree;
    auto* area = tree.get_root()->add_child<Area2D>();
    area->add_child<CollisionShape2D>(Shape2D::rectangle({20, 20}));
    int entered = 0;
    int exited = 0;
    area->body_entered.connect([&](Node2D*) { ++entered; });
    area->body_exited.connect([&](Node2D*) { ++exited; });

    auto* body = tree.get_root()->add_child<Faller>(Shape2D::circle(3));
    body->gravity = false;
    body->position = {-60, 0};
    body->velocity = {120, 0};  // crosses the area in about a second
    run_ticks(tree, 30);
    CHECK(entered == 1 && exited == 0);
    CHECK(area->get_overlapping_bodies().size() == 1);
    run_ticks(tree, 60);
    CHECK(entered == 1 && exited == 1);
    CHECK(area->get_overlapping_bodies().empty());

    // A body leaving the tree while inside counts as exiting.
    body->position = {0, 0};
    body->velocity = {};
    run_ticks(tree, 1);
    CHECK(entered == 2);
    body->queue_free();
    run_ticks(tree, 1);
    CHECK(exited == 2);
}

// --- Drawing and cameras -------------------------------------------------

class RecordingCanvas : public Canvas {
public:
    std::vector<Vec2> rect_positions;
    int polygons = 0;

protected:
    void backend_fill_rect(Vec2 position, Vec2, Color) override { rect_positions.push_back(position); }
    void backend_line(Vec2, Vec2, Color) override {}
    void backend_fill_convex(const Vec2*, int, Color) override { ++polygons; }
    void backend_text(Vec2, std::string_view, Color, int) override {}
};

class Dot : public Node2D {
public:
    Dot() : Node2D("Dot") {}

protected:
    void _draw(Canvas& canvas) override { canvas.fill_rect({0, 0}, {1, 1}, Color{}); }
};

void test_camera_and_layers() {
    SceneTree tree;
    tree.viewport_size = {360, 240};
    auto* dot = tree.get_root()->add_child<Dot>();
    dot->position = {500, 100};
    auto* camera = tree.get_root()->add_child<Camera2D>();
    camera->position = {500, 100};
    camera->limit_left = 0;
    camera->limit_top = 0;
    camera->limit_right = 600;
    camera->limit_bottom = 240;
    CHECK(camera->is_current());

    // Centred on x = 500, but the right limit stops the view at 600, so
    // the screen's left edge is 240; vertically the view fits exactly.
    CHECK(near(camera->get_screen_origin(tree.viewport_size).x, 240));
    CHECK(near(camera->get_screen_origin(tree.viewport_size).y, 0));

    auto* layer = tree.get_root()->add_child<CanvasLayer>();
    auto* hud_dot = layer->add_child<Dot>();
    hud_dot->position = {10, 10};

    RecordingCanvas canvas;
    tree.draw(canvas);
    CHECK(canvas.rect_positions.size() == 2);
    CHECK(canvas.rect_positions.size() == 2 && near(canvas.rect_positions[0].x, 260));
    CHECK(canvas.rect_positions.size() == 2 && near(canvas.rect_positions[1].x, 10));
    CHECK(near(tree.screen_to_world({0, 0}).x, 240));

    // A rotated node draws its rectangle as a polygon.
    dot->rotation = 0.5f;
    canvas.rect_positions.clear();
    tree.draw(canvas);
    CHECK(canvas.polygons == 1);
    CHECK(canvas.rect_positions.size() == 1);  // only the HUD dot

    // Children inherit the parent's transform.
    auto* child = dot->add_child<Dot>();
    child->position = {2, 0};
    dot->rotation = 0;
    canvas.rect_positions.clear();
    tree.draw(canvas);
    CHECK(canvas.rect_positions.size() == 3 && near(canvas.rect_positions[1].x, 262));
}

// --- Scene files ---------------------------------------------------------

void test_parse_values() {
    Value v;
    std::string err;
    CHECK(parse_value("true", &v, &err) && v.type == Value::Type::Bool && v.boolean);
    CHECK(parse_value(" -12.5 ", &v, &err) && v.type == Value::Type::Number && near(v.number, -12.5));
    CHECK(parse_value("1e3", &v, &err) && near(v.number, 1000));
    CHECK(parse_value("\"a \\\"b\\\"; c\"", &v, &err) && v.string == "a \"b\"; c");
    CHECK(parse_value("Vector2(3, -4.5)", &v, &err) && near(v.vector.x, 3) && near(v.vector.y, -4.5));
    CHECK(parse_value("Color8(10, 20, 30)", &v, &err) && v.color.r == 10 && v.color.b == 30 &&
          v.color.a == 255);
    CHECK(parse_value("Color(1, 0.5, 0, 0)", &v, &err) && v.color.r == 255 && v.color.g == 128 &&
          v.color.a == 0);
    CHECK(parse_value("Rectangle(20, 28)", &v, &err) && v.type == Value::Type::Shape &&
          near(v.shape.size.y, 28));
    CHECK(parse_value("Circle(14)", &v, &err) && v.shape.type == Shape2D::Type::Circle);

    CHECK(!parse_value("Vector2(1)", &v, &err) && err.find("2 numbers") != std::string::npos);
    CHECK(!parse_value("Color8(300, 0, 0)", &v, &err));
    CHECK(!parse_value("Circle(-1)", &v, &err));
    CHECK(!parse_value("Banana(1)", &v, &err) && err.find("Banana") != std::string::npos);
    CHECK(!parse_value("\"unterminated", &v, &err));
    CHECK(!parse_value("12abc", &v, &err));
    CHECK(!parse_value("", &v, &err));

    // Typed reads only accept matching values.
    int i = 0;
    uint32_t u = 0;
    parse_value("2.5", &v, &err);
    CHECK(!v.get(&i));
    parse_value("-1", &v, &err);
    CHECK(v.get(&i) && i == -1 && !v.get(&u));
    std::string s;
    CHECK(!v.get(&s));
}

void test_load_scene() {
    NodeRegistry registry;
    register_engine_types(registry);
    const char* text = R"(
; a comment
[scene format=1]

[node name="Main" type="Node2D"]
position = Vector2(5, 6)

[node name="Body" type="CharacterBody2D" parent="."]
position = Vector2(100, 50)
motion_mode = "floating"
collision_layer = 2
collision_mask = 5

[node name="Shape" type="CollisionShape2D" parent="Body"]
shape = Circle(7)

[node name="Camera" type="Camera2D" parent="Body"]
limit_right = 900   ; trailing comment

[node name="Hud" type="CanvasLayer" parent="."]
layer = 3
)";
    SceneError error;
    auto scene = load_scene(text, registry, "test", &error);
    CHECK(scene != nullptr);
    if (!scene) {
        std::printf("  %s\n", error.to_string().c_str());
        return;
    }
    CHECK(scene->get_name() == "Main");
    CHECK(scene->get_child_count() == 2);
    auto* body = static_cast<CharacterBody2D*>(scene->get_node("Body"));
    CHECK(body && near(body->position.x, 100));
    CHECK(body && body->motion_mode == CharacterBody2D::MotionMode::Floating);
    CHECK(body && body->collision_layer == 2 && body->collision_mask == 5);
    auto* shape = static_cast<CollisionShape2D*>(scene->get_node("Body/Shape"));
    CHECK(shape && shape->shape.type == Shape2D::Type::Circle && near(shape->shape.radius, 7));
    auto* camera = static_cast<Camera2D*>(scene->get_node("Body/Camera"));
    CHECK(camera && near(camera->limit_right, 900));
    auto* hud = scene->get_node("Hud");
    CHECK(hud && hud->as_canvas_layer() && hud->as_canvas_layer()->layer == 3);

    // In a tree, the shape joins the body and the camera becomes current.
    SceneTree tree;
    tree.get_root()->add_child(std::move(scene));
    CHECK(body->get_shapes().size() == 1);
    CHECK(camera->is_current());
}

void check_scene_error(const char* text, int line, const char* fragment) {
    NodeRegistry registry;
    register_engine_types(registry);
    SceneError error;
    auto scene = load_scene(text, registry, "bad", &error);
    CHECK(scene == nullptr);
    bool ok = error.line == line && error.message.find(fragment) != std::string::npos;
    if (!ok) std::printf("  got: %s\n", error.to_string().c_str());
    CHECK(ok);
}

void test_scene_errors() {
    check_scene_error("[node name=\"A\" type=\"Nope\"]", 1, "unknown node type 'Nope'");
    check_scene_error("[node name=\"A\" type=\"Node2D\"]\nsize = Vector2(1, 2)", 2,
                      "has no property 'size'");
    check_scene_error("[node name=\"A\" type=\"Node2D\"]\nposition = 3", 2, "has no property 'position'");
    check_scene_error("[node name=\"A\" type=\"Node2D\"]\nposition = Vector2(1, x)", 2, "position:");
    check_scene_error("[node name=\"A\" type=\"Node\"]\n[node name=\"B\" type=\"Node\" parent=\"C\"]", 2,
                      "parent 'C' not found");
    check_scene_error("[node name=\"A\" type=\"Node\"]\n[node name=\"B\" type=\"Node\"]", 2,
                      "only the first node is the root");
    check_scene_error("position = Vector2(1, 2)", 1, "property before any [node]");
    check_scene_error("[thing]", 1, "unknown section");
    check_scene_error("[scene format=2]", 1, "unsupported scene format");
    check_scene_error("; nothing here\n", 0, "no nodes");

    SceneError error;
    NodeRegistry registry;
    CHECK(load_scene_file("/nonexistent/x.scene", registry, &error) == nullptr);
    CHECK(error.message.find("cannot open") != std::string::npos);
}

// --- Sprites -------------------------------------------------------------

// Pretends every texture is 160×100 and records texture draws.
class TextureCanvas : public Canvas {
public:
    struct Draw {
        Vec2 source;
        Vec2 source_size;
        Vec2 corners[4];
    };
    std::vector<Draw> draws;
    std::vector<std::string> requested;

protected:
    void backend_fill_rect(Vec2, Vec2, Color) override {}
    void backend_line(Vec2, Vec2, Color) override {}
    void backend_fill_convex(const Vec2*, int, Color) override {}
    void backend_text(Vec2, std::string_view, Color, int) override {}
    int backend_texture(std::string_view path, Vec2* size) override {
        requested.emplace_back(path);
        if (path == "missing.png") return -1;
        *size = {160, 100};
        return 0;
    }
    void backend_draw_texture(int, Vec2 source, Vec2 source_size, const Vec2 corners[4], Color) override {
        draws.push_back({source, source_size, {corners[0], corners[1], corners[2], corners[3]}});
    }
};

void test_sprite_frames() {
    SceneTree tree;
    auto* sprite = tree.get_root()->add_child<Sprite2D>();
    sprite->texture = "sheet.png";
    sprite->hframes = 4;  // 40×50 frames
    sprite->vframes = 2;
    sprite->position = {100.25f, 50};
    sprite->set_frame_coords(3, 1);
    CHECK(sprite->frame == 7 && sprite->get_frame_column() == 3 && sprite->get_frame_row() == 1);

    TextureCanvas canvas;
    tree.draw(canvas);
    CHECK(canvas.draws.size() == 1);
    if (canvas.draws.size() != 1) return;
    const auto& d = canvas.draws[0];
    CHECK(near(d.source.x, 120) && near(d.source.y, 50));
    CHECK(near(d.source_size.x, 40) && near(d.source_size.y, 50));
    // Centred on the node, snapped to a whole pixel (100.25 - 20 -> 80).
    CHECK(near(d.corners[0].x, 80) && near(d.corners[0].y, 25));
    CHECK(near(d.corners[2].x, 120) && near(d.corners[2].y, 75));

    // Not centred, with an offset; frames wrap around.
    sprite->centered = false;
    sprite->offset = {2, 3};
    sprite->frame = 9;  // wraps to 1
    sprite->position = {100, 50};
    canvas.draws.clear();
    tree.draw(canvas);
    CHECK(canvas.draws.size() == 1 && near(canvas.draws[0].source.x, 40) &&
          near(canvas.draws[0].corners[0].x, 102) && near(canvas.draws[0].corners[0].y, 53));

    // A texture that can't load draws nothing.
    sprite->texture = "missing.png";
    canvas.draws.clear();
    tree.draw(canvas);
    CHECK(canvas.draws.empty());
}

void test_sprite_from_scene() {
    NodeRegistry registry;
    register_engine_types(registry);
    SceneError error;
    auto scene = load_scene(R"([node name="S" type="Sprite2D"]
texture = "res://a.png"
hframes = 16
vframes = 7
frame = 17
centered = false
offset = Vector2(1, 2)
modulate = Color8(255, 255, 255, 128)
)", registry, "sprite", &error);
    CHECK(scene != nullptr);
    if (!scene) return;
    Sprite2D* s = scene->as_sprite2d();
    CHECK(s && s->texture == "res://a.png" && s->hframes == 16 && s->vframes == 7);
    CHECK(s && s->get_frame_column() == 1 && s->get_frame_row() == 1 && !s->centered);
    CHECK(s && s->modulate.a == 128 && near(s->offset.y, 2));
    check_scene_error("[node name=\"S\" type=\"Sprite2D\"]\nhframes = 0", 2, "hframes");
}

// --- Instancing and changing scenes ---------------------------------------

void write_file(const char* path, const char* text) {
    FILE* f = std::fopen(path, "wb");
    if (!f) return;
    std::fputs(text, f);
    std::fclose(f);
}

void test_instancing_and_changing_scenes() {
    // Written beside the test binary (CTest runs it in the build folder).
    write_file("test_unit.scene", "[node name=\"Unit\" type=\"Node2D\"]\nposition = Vector2(5, 6)\n");
    write_file("test_level.scene", "[node name=\"Level\" type=\"Node\"]\n[node name=\"A\" type=\"Node2D\" parent=\".\"]\n");

    NodeRegistry registry;
    register_engine_types(registry);
    SceneTree tree;
    tree.registry = &registry;
    tree.res_root = ".";
    CHECK(tree.resolve_path("res://x/y.png") == "./x/y.png");
    CHECK(tree.resolve_path("other.png") == "other.png");

    // Each instance is a fresh copy.
    SceneError error;
    auto a = tree.instantiate("res://test_unit.scene", &error);
    auto b = tree.instantiate("res://test_unit.scene", &error);
    CHECK(a && b && a.get() != b.get());
    if (a) CHECK(near(a->as_node2d()->position.y, 6));
    CHECK(tree.instantiate("res://missing.scene", &error) == nullptr);
    CHECK(error.message.find("cannot open") != std::string::npos);

    // change_scene_now replaces the current scene; reload is deferred to
    // the end of the frame and starts it fresh.
    CHECK(tree.change_scene_now("res://test_level.scene", &error));
    Node* first = tree.get_current_scene();
    CHECK(first && first->get_name() == "Level" && first->is_inside_tree());
    first->add_child<Node>("Extra");
    CHECK(first->get_child_count() == 2);
    tree.reload_current_scene();
    CHECK(tree.get_current_scene() == first);  // not yet
    tree.advance(1.0 / 60.0);
    Node* second = tree.get_current_scene();
    CHECK(second && second->get_child_count() == 1);
    CHECK(tree.get_root()->get_child_count() == 1);  // the old scene is gone

    // A failed change keeps the old scene.
    CHECK(!tree.change_scene_now("res://missing.scene", &error));
    CHECK(tree.get_current_scene() == second);
    std::remove("test_unit.scene");
    std::remove("test_level.scene");
}

void test_scene_tree_pause() {
    Log log;
    SceneTree tree;

    // Pausable parent with Inherit, WhenPaused, and Always children.
    Node* parent = tree.get_root()->add_child<Probe>("Parent", &log);
    parent->process_mode = Node::ProcessMode::Pausable;
    auto* inherit_child = parent->add_child<Probe>("Inherit", &log);
    auto* paused_child = parent->add_child<Probe>("WhenPaused", &log);
    paused_child->process_mode = Node::ProcessMode::WhenPaused;
    auto* always_child = parent->add_child<Probe>("Always", &log);
    always_child->process_mode = Node::ProcessMode::Always;

    // 1. Unpaused: Pausable + Inherit + Always run; WhenPaused does not.
    tree.advance(tree.get_physics_delta());
    CHECK(parent->can_process());
    CHECK(inherit_child->can_process());
    CHECK(!paused_child->can_process());
    CHECK(always_child->can_process());
    CHECK(static_cast<Probe*>(parent)->physics_calls == 1);
    CHECK(static_cast<Probe*>(inherit_child)->physics_calls == 1);
    CHECK(static_cast<Probe*>(paused_child)->physics_calls == 0);
    CHECK(static_cast<Probe*>(always_child)->physics_calls == 1);
    CHECK(static_cast<Probe*>(inherit_child)->process_calls == 1);
    CHECK(static_cast<Probe*>(paused_child)->process_calls == 0);
    CHECK(static_cast<Probe*>(always_child)->process_calls == 1);

    // 2. Paused: WhenPaused + Always run even under a Pausable parent; Inherit freezes.
    tree.paused = true;
    tree.advance(tree.get_physics_delta());
    CHECK(!parent->can_process());
    CHECK(!inherit_child->can_process());
    CHECK(paused_child->can_process());
    CHECK(always_child->can_process());
    CHECK(static_cast<Probe*>(parent)->physics_calls == 1);
    CHECK(static_cast<Probe*>(inherit_child)->physics_calls == 1);
    CHECK(static_cast<Probe*>(paused_child)->physics_calls == 1);
    CHECK(static_cast<Probe*>(always_child)->physics_calls == 2);
    CHECK(static_cast<Probe*>(inherit_child)->process_calls == 1);
    CHECK(static_cast<Probe*>(paused_child)->process_calls == 1);
    CHECK(static_cast<Probe*>(always_child)->process_calls == 2);

    // 3. Area2D overlaps freeze while paused and fire once resumed.
    auto* area_a = tree.get_root()->add_child<Area2D>("AreaA");
    area_a->collision_layer = 1;
    area_a->collision_mask = 2;
    area_a->add_child<CollisionShape2D>(Shape2D::circle(10));
    auto* area_b = tree.get_root()->add_child<Area2D>("AreaB");
    area_b->collision_layer = 2;
    area_b->collision_mask = 0;
    area_b->add_child<CollisionShape2D>(Shape2D::circle(10));
    int entered = 0;
    area_a->area_entered.connect([&](Area2D*) { ++entered; });

    tree.advance(tree.get_physics_delta());
    CHECK(entered == 0);
    tree.paused = false;
    tree.advance(tree.get_physics_delta());
    CHECK(entered == 1);

    // 4. process_mode property parsing and scene-change unpause reset.
    Value v;
    std::string err;
    CHECK(parse_value("\"when_paused\"", &v, &err) && inherit_child->set("process_mode", v));
    CHECK(inherit_child->process_mode == Node::ProcessMode::WhenPaused);
    CHECK(parse_value("\"always\"", &v, &err) && inherit_child->set("process_mode", v));
    CHECK(inherit_child->process_mode == Node::ProcessMode::Always);
    CHECK(parse_value("\"pausable\"", &v, &err) && inherit_child->set("process_mode", v));
    CHECK(inherit_child->process_mode == Node::ProcessMode::Pausable);
    CHECK(parse_value("\"inherit\"", &v, &err) && inherit_child->set("process_mode", v));
    CHECK(inherit_child->process_mode == Node::ProcessMode::Inherit);
    CHECK(parse_value("\"bogus\"", &v, &err) && !inherit_child->set("process_mode", v));

    write_file("test_pause_scene.scene", "[node name=\"S\" type=\"Node\"]\nprocess_mode = \"when_paused\"\n");
    NodeRegistry registry;
    register_engine_types(registry);
    tree.registry = &registry;
    tree.res_root = ".";
    tree.paused = true;
    SceneError scene_err;
    CHECK(tree.change_scene_now("res://test_pause_scene.scene", &scene_err));
    CHECK(!tree.paused);
    CHECK(tree.get_current_scene() &&
          tree.get_current_scene()->process_mode == Node::ProcessMode::WhenPaused);
    std::remove("test_pause_scene.scene");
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

struct PromptCallLogCanvas : Canvas {
    int rects = 0;
    int lines = 0;
    int polygons = 0;
    std::vector<std::string> texts;

protected:
    void backend_fill_rect(Vec2, Vec2, Color) override { ++rects; }
    void backend_line(Vec2, Vec2, Color) override { ++lines; }
    void backend_fill_convex(const Vec2*, int, Color) override { ++polygons; }
    void backend_text(Vec2, std::string_view text, Color, int) override {
        texts.emplace_back(text);
    }
};

// The player takes a bot's controls by using them, and gives them back.
void test_input_takeover() {
    Input in;
    in.set_device_strength("fire", 1);
    in.set_device_strength("fire", 0);
    CHECK(!in.has_autopilot() && !in.is_player_in_control());

    in.set_autopilot_strength("accelerate", 1);
    in.end_physics_tick();
    CHECK(in.is_action_pressed("accelerate") && !in.is_player_in_control());
    // Leaving and the debug view work without taking over.
    in.set_device_strength("back", 1);
    in.set_device_strength("debug_collisions", 1);
    CHECK(in.is_action_just_pressed("back") && in.is_action_pressed("accelerate") && !in.is_player_in_control());

    // The bot's keys go up at once, and it can press what it likes.
    in.set_device_strength("move_left", 1);
    CHECK(in.is_player_in_control() && in.is_action_just_pressed("move_left"));
    CHECK(!in.is_action_pressed("accelerate") && in.is_action_just_released("accelerate"));
    in.set_autopilot_strength("move_left", 0);
    in.set_autopilot_strength("move_right", 1);
    CHECK(in.get_axis("move_left", "move_right") == -1);
    in.set_device_strength("move_left", 0);
    CHECK(in.is_player_in_control() && in.get_axis("move_left", "move_right") == 0);

    // Given back with a stick still held: only the bot's keys count.
    in.set_device_strength("move_left", 1);
    in.end_physics_tick();
    in.give_back_controls();
    CHECK(!in.is_player_in_control() && in.get_axis("move_left", "move_right") == 1);
    CHECK(in.is_action_pressed("accelerate"));
    in.set_device_strength("move_left", 0);
    CHECK(!in.is_player_in_control());
}

void test_input_device_and_gamepad() {
    Input in;
    CHECK(in.active_device() == InputDevice::KeyboardMouse);
    in.set_active_device(InputDevice::Gamepad);
    CHECK(in.active_device() == InputDevice::Gamepad);

    GamepadState& pad = in.gamepad();
    CHECK(!pad.connected);
    pad.connected = true;
    pad.set_button(GamepadButton::South, true);
    pad.set_button(GamepadButton::LeftShoulder, true);
    CHECK(pad.is_pressed(GamepadButton::South));
    CHECK(pad.is_pressed(GamepadButton::LeftShoulder));
    CHECK(!pad.is_pressed(GamepadButton::East));
    CHECK(gamepad_face_mask(pad) == kFaceSouth);

    pad.set_button(GamepadButton::South, false);
    pad.set_button(GamepadButton::East, true);
    CHECK(!pad.is_pressed(GamepadButton::South));
    CHECK(gamepad_face_mask(pad) == kFaceEast);
}

void test_input_prompts() {
    const PromptGlyph kb_restart = prompt_for_action("restart", InputDevice::KeyboardMouse);
    CHECK(kb_restart.kind == PromptGlyphKind::Text && std::string_view(kb_restart.text) == "R");

    const PromptGlyph pad_restart = prompt_for_action("restart", InputDevice::Gamepad);
    CHECK(pad_restart.kind == PromptGlyphKind::Badge &&
          std::string_view(pad_restart.text) == "START");

    const PromptGlyph touch_restart = prompt_for_action("restart", InputDevice::Touch);
    CHECK(touch_restart.kind == PromptGlyphKind::Text &&
          std::string_view(touch_restart.text) == "TAP");

    CHECK(prompt_for_action("move_left", InputDevice::KeyboardMouse).kind == PromptGlyphKind::KeyLeft);
    CHECK(prompt_for_action("move_right", InputDevice::KeyboardMouse).kind == PromptGlyphKind::KeyRight);
    CHECK(prompt_for_action("move_left", InputDevice::Gamepad).kind == PromptGlyphKind::DpadLeft);
    CHECK(prompt_for_action("move_right", InputDevice::Gamepad).kind == PromptGlyphKind::DpadRight);
    CHECK(prompt_for_action("move_left", InputDevice::Touch).kind == PromptGlyphKind::None);
    CHECK(prompt_for_action("move_right", InputDevice::Pen).kind == PromptGlyphKind::None);
    CHECK(prompt_for_action("ui_accept", InputDevice::Gamepad).face_mask == kFaceSouth);
    CHECK(prompt_for_action("ui_cancel", InputDevice::Gamepad).face_mask == kFaceEast);
    CHECK(std::string_view(prompt_for_action("ui_accept", InputDevice::KeyboardMouse).text) == "ENTER");
    CHECK(std::string_view(prompt_for_action("ui_cancel", InputDevice::KeyboardMouse).text) == "ESC");
    CHECK(std::string_view(prompt_for_action("ui_accept", InputDevice::Touch).text) == "TAP");

    const PromptGlyph pad_fire = prompt_for_action("fire", InputDevice::Gamepad);
    CHECK(pad_fire.kind == PromptGlyphKind::FaceDiamond && pad_fire.face_mask == kFaceSouth);

    CHECK(prompt_for_action("debug_collisions", InputDevice::KeyboardMouse).kind ==
          PromptGlyphKind::Text);
    CHECK(prompt_for_action("debug_collisions", InputDevice::Gamepad).kind ==
          PromptGlyphKind::None);
    CHECK(prompt_for_action("debug_collisions", InputDevice::Touch).kind == PromptGlyphKind::None);
    CHECK(prompt_for_action("left_bumper", InputDevice::Gamepad).kind == PromptGlyphKind::Badge);
    CHECK(prompt_for_action("right_bumper", InputDevice::KeyboardMouse).kind ==
          PromptGlyphKind::None);

    PromptCallLogCanvas canvas;
    draw_prompt_line(canvas, {10, 20}, "PRESS ", pad_restart, " TO PLAY AGAIN", 2, Color{},
                     Color{});
    CHECK(canvas.rects >= 1 && canvas.lines >= 4);
    CHECK((canvas.texts == std::vector<std::string>{"PRESS ", "START", " TO PLAY AGAIN"}));

    PromptCallLogCanvas diamond_canvas;
    draw_prompt_glyph(diamond_canvas, {10, 20}, pad_fire, 2, Color{}, Color{});
    // 1 active dot (fill_circle -> fill_convex) + 3 inactive dots (3 fill_circle + stroke_circle lines)
    CHECK(diamond_canvas.polygons == 4);
    CHECK(diamond_canvas.lines > 0);
}

void test_audio_queue_and_mixer() {
    Audio q;
    q.play("", 0.5f);
    q.play("res://assets/sfx/ignored.wav", 0.0f);
    q.play("res://assets/sfx/ignored.wav", -1.0f);
    CHECK(q.pending().empty());

    q.play("res://assets/sfx/player-shot.wav", 0.30f);
    q.play("res://assets/sfx/boom.wav", 5.0f);  // clamped to 2.0f
    CHECK(q.pending().size() == 2);
    CHECK(near(q.pending()[1].gain, 2.0));

    const auto drained = q.take_pending();
    CHECK(drained.size() == 2);
    CHECK(q.pending().empty());

    q.play("res://assets/sfx/warning.wav", 0.35f);
    q.clear_pending();
    CHECK(q.pending().empty());

    SoundMixer mixer;
    const int empty_clip = mixer.add_clip("empty", {});
    const int c1 = mixer.add_clip("c1", {0.5f, 0.5f, -0.5f});
    const int c2 = mixer.add_clip("c2", {0.4f, 0.4f});
    CHECK(mixer.find_clip("c1") == c1);
    CHECK(mixer.find_clip("missing") == -1);

    mixer.trigger(empty_clip, 1.0f);
    mixer.trigger(c1, 0.5f);   // 0.25, 0.25, -0.25
    mixer.trigger(c2, 1.0f);   // 0.40, 0.40
    float buf[4]{};
    mixer.mix(buf, 4);
    CHECK(near(buf[0], 0.65));
    CHECK(near(buf[1], 0.65));
    CHECK(near(buf[2], -0.25));
    CHECK(near(buf[3], 0.0));

    // Voice stealing + soft clipping past kMaxVoices keeps output bounded within [-1, 1].
    for (int i = 0; i < SoundMixer::kMaxVoices + 6; ++i) {
        mixer.trigger(c1, 2.0f);
    }
    mixer.mix(buf, 4);
    for (float s : buf) {
        CHECK(s >= -1.0f && s <= 1.0f);
    }
}

void test_late_music() {
    std::map<std::string, SoundFile, std::less<>> files{{"loop", SoundFile::Loading}, {"other", SoundFile::Loading},
                                                        {"win", SoundFile::Loading}, {"here", SoundFile::Ready}};
    Audio q;
    q.file_state = [&](std::string_view path) { return files.find(path)->second; };
    const auto take = [&] {
        std::string out;
        for (const auto& cmd : q.take_pending_music())
            out += cmd.kind == MusicCommand::Kind::Stop ? std::string("stop ") : cmd.path + " ";
        return out;
    };

    // It ends the track before it, and starts once when its file arrives.
    q.play_music("here");
    CHECK(take() == "here ");
    q.play_music("loop", 0.4f);
    CHECK(take() == "stop ");
    CHECK(take().empty());
    files["loop"] = SoundFile::Ready;
    q.play_track(1, "here", 1, true, 0);
    CHECK(take() == "here loop ");
    CHECK(take().empty());

    // Nothing starts late once the game has moved on, or if it plays only once.
    files["loop"] = SoundFile::Loading;
    q.play_music("loop");
    q.play_music("other");
    q.play_track(1, "loop", 1, true, 0);
    q.stop_track(1, 0);
    q.play_track(2, "win", 1, false, 0);
    CHECK(take() == "stop stop stop stop stop ");
    files["loop"] = files["win"] = SoundFile::Ready;
    CHECK(take().empty());
    files["other"] = SoundFile::Failed;
    CHECK(take().empty());
    files["other"] = SoundFile::Ready;
    CHECK(take().empty());

    files["win"] = SoundFile::Loading;
    q.play("win");
    q.play("here");
    const auto sounds = q.take_pending();
    CHECK(sounds.size() == 1 && sounds[0].path == "here");
}

void test_music_channel() {
    Audio q;
    q.play_music("", 0.5f, true);
    q.play_music("res://assets/music/ignored.wav", 0.0f, true);
    q.play_music("res://assets/music/ignored.wav", -0.2f, true);
    CHECK(q.pending_music().empty());

    q.play_music("res://assets/music/town-sweep-loop.wav", 0.35f, true);
    q.stop_music();
    CHECK(q.pending_music().size() == 2);
    CHECK(q.pending_music()[0].kind == MusicCommand::Kind::Play &&
          near(q.pending_music()[0].gain, 0.35) && q.pending_music()[0].loop);
    CHECK(q.pending_music()[1].kind == MusicCommand::Kind::Stop);

    const auto drained = q.take_pending_music();
    CHECK(drained.size() == 2);
    CHECK(q.pending_music().empty());

    q.play_music("res://assets/music/town-sweep-win.wav", 0.55f, false);
    q.clear_pending();
    CHECK(q.pending_music().empty());

    SoundMixer mixer;
    const int sfx = mixer.add_clip("sfx", {0.5f});
    const int loop = mixer.add_clip("loop", {0.2f, 0.4f});
    const int oneshot = mixer.add_clip("oneshot", {0.3f, 0.6f});

    // Music loops seamlessly across the buffer boundary and mixes with SFX voices.
    mixer.play_music(loop, 0.5f, true);
    mixer.trigger(sfx, 1.0f);
    float buf[5]{};
    mixer.mix(buf, 5);
    CHECK(near(buf[0], 0.60));  // 0.50 sfx + 0.10 loop[0]
    CHECK(near(buf[1], 0.20));  // loop[1]
    CHECK(near(buf[2], 0.10));  // loop[0] wrapped
    CHECK(near(buf[3], 0.20));  // loop[1]
    CHECK(near(buf[4], 0.10));  // loop[0] wrapped

    // Flooding SFX voices does not steal the dedicated music channel (cursor was 1).
    for (int i = 0; i < SoundMixer::kMaxVoices + 6; ++i) {
        mixer.trigger(sfx, 0.04f);  // 24 * 0.5 * 0.04 = 0.48 peak SFX
    }
    mixer.mix(buf, 2);
    CHECK(near(buf[0], 0.68));  // 0.48 SFX + 0.20 loop[1]
    CHECK(near(buf[1], 0.10));  // loop[0] wrapped uninterrupted

    // stop_music silences immediately.
    mixer.stop_music();
    mixer.mix(buf, 2);
    CHECK(near(buf[0], 0.0));
    CHECK(near(buf[1], 0.0));

    // One-shot music stops cleanly after the end of the clip.
    mixer.play_music(oneshot, 0.5f, false);
    mixer.mix(buf, 4);
    CHECK(near(buf[0], 0.15));
    CHECK(near(buf[1], 0.30));
    CHECK(near(buf[2], 0.0));
    CHECK(near(buf[3], 0.0));

    // A motor can change speed and fade out while music and a siren keep looping.
    const int low = mixer.add_clip("low", {0.1f});
    const int high = mixer.add_clip("high", {0.3f});
    mixer.play_music(low, 1, true);
    mixer.play_track(1, low, 1, true, 0);
    mixer.play_track(2, low, 1, true, 0);
    mixer.play_track(1, high, 1, true, 10);
    float ramp[442]{};
    mixer.mix(ramp, 442);
    CHECK(near(ramp[0], 0.3 + 0.2 / 441));
    CHECK(near(ramp[440], 0.5));
    CHECK(near(ramp[441], 0.5));
    mixer.stop_track(1, 10);
    mixer.mix(ramp, 442);
    CHECK(near(ramp[441], 0.2));
    mixer.stop_track(2, 0);
    mixer.mix(buf, 1);
    CHECK(near(buf[0], 0.1));
}

}  // namespace

static void test_group_rollback() {
    SceneTree tree;
    auto& space = tree.physics_space();
    struct Mover : CharacterBody2D {
        Mover() : CharacterBody2D("Mover") {}
        void _physics_process(double) override { move_and_slide(); }
    };
    write_file("group.scene", "[node name=\"Group\" type=\"Node\"]\n");
    NodeRegistry registry;
    register_engine_types(registry);
    tree.registry = &registry;
    tree.res_root = ".";
    SceneError error;
    CHECK(tree.change_scene_now("res://group.scene", &error));
    std::remove("group.scene");
    Node* group = tree.get_current_scene();
    if (!group) return;
    auto* a = group->add_child<Mover>();
    auto* b = group->add_child<Mover>();
    auto* area = group->add_child<Area2D>();
    for (auto* body : {a, b}) body->add_child<CollisionShape2D>(Shape2D::circle(1));
    area->add_child<CollisionShape2D>(Shape2D::circle(1));
    int enters = 0;
    area->body_entered.connect([&](Node2D*) { ++enters; });
    b->position = {6, 0};
    b->velocity = {60, 0};
    space.correct_body(*a, {}, {60, 0});
    space.finish_corrections();
    CHECK(enters == 0 && area->get_overlapping_bodies().size() == 1);
    StateBuffer checkpoint;
    tree.save_state(checkpoint);
    const double dt = tree.get_physics_delta();
    tree.step_prediction_group({a}, 12, 2 * dt);
    CHECK(near(a->position.x, 2) && near(tree.get_physics_delta(), dt));
    tree.step_prediction_group({a}, 14, 4 * dt);
    CHECK(near(a->position.x, 4) && a->is_on_wall());
    CHECK(near(b->position.x, 6) && near(b->velocity.x, 60));
    CHECK(area->get_overlapping_bodies().empty());
    space.default_gravity = {};
    CHECK(tree.load_state(checkpoint));
    CHECK(near(space.default_gravity.y, 980) && tree.get_physics_tick() == 0);
    CHECK(area->get_overlapping_bodies().size() == 1 && enters == 0);
    CHECK(a->position == Vec2{} && !a->is_on_wall() && a->get_slide_collisions().empty());
    tree.step_prediction_group({a}, 12, 2 * dt);
    tree.step_prediction_group({a}, 14, 4 * dt);
    CHECK(near(a->position.x, 4) && a->is_on_wall() && enters == 0);
    CHECK(!a->get_slide_collisions().empty() && a->get_slide_collisions().front().collider == b);
    CHECK(tree.load_state(checkpoint));
    tree.step_prediction_group({b}, 1, dt);
    CHECK(near(b->position.x, 7) && enters == 0 && !a->is_on_wall());
    space.correct_body(*a, {-3, 0}, {120, 0});
    space.finish_corrections();
    tree.step_prediction_group({a}, 2, dt);
    CHECK(enters == 1);
}

void test_window_tiles() {
    WindowTile tile;
    CHECK(parse_window_tile("3/4", &tile) && tile.number == 3 && tile.count == 4);
    for (const char* bad : {"", "3", "3/", "0/4", "5/4", "1/5", "1/0", "1/4x", "a/4", "-1/4"}) {
        CHECK(!parse_window_tile(bad, &tile));
    }
    CHECK(tile.number == 3 && tile.count == 4);

    // A display to the right of another, its taskbar along the top; a small
    // display; and one too small for the borders.
    const WindowBorders borders{8, 31, 8, 8};
    for (const WindowRect usable : {WindowRect{1920, 48, 2560, 1392}, WindowRect{0, 0, 1366, 728},
                                    WindowRect{0, 0, 20, 20}}) {
        const bool fits = usable.width > 100;
        for (int count = 1; count <= WindowTile::kMax; ++count) {
            std::vector<WindowRect> outer;
            for (int k = 1; k <= count; ++k) {
                const WindowRect r = place_window(usable, {k, count}, borders, 720, 480);
                CHECK(r.width >= 1 && r.height >= 1);
                CHECK(r.width <= 720 && r.height <= 480);
                if (usable.width == 2560) CHECK(r.width == 720 && r.height == 480);
                if (!fits) continue;
                CHECK(std::abs(r.width * 480 - r.height * 720) <= 720);
                const WindowRect o{r.x - borders.left, r.y - borders.top,
                                   r.width + borders.left + borders.right,
                                   r.height + borders.top + borders.bottom};
                CHECK(o.x >= usable.x && o.y >= usable.y);
                CHECK(o.x + o.width <= usable.x + usable.width);
                CHECK(o.y + o.height <= usable.y + usable.height);
                for (const WindowRect& other : outer) {
                    CHECK(o.x >= other.x + other.width || other.x >= o.x + o.width ||
                          o.y >= other.y + other.height || other.y >= o.y + o.height);
                }
                outer.push_back(o);
            }
            if (fits && count == 4) {  // reading order
                CHECK(outer[1].x > outer[0].x && outer[1].y == outer[0].y);
                CHECK(outer[2].x == outer[0].x && outer[2].y > outer[0].y);
                CHECK(outer[3].x == outer[1].x && outer[3].y == outer[2].y);
                // Packed 8 apart, from the display's upper left.
                CHECK(outer[0].x == usable.x + 8 && outer[0].y == usable.y + 8);
                CHECK(outer[1].x == outer[0].x + outer[0].width + 8);
                CHECK(outer[2].y == outer[0].y + outer[0].height + 8);
            }
        }
    }
}

int main() {
    test_window_tiles();
    test_group_rollback();
    test_lifecycle_order();
    test_get_node_paths();
    test_groups();
    test_queue_free();
    test_signals();
    test_fixed_tick();
    test_input();
    test_input_takeover();
    test_input_device_and_gamepad();
    test_input_prompts();
    test_audio_queue_and_mixer();
    test_music_channel();
    test_late_music();
    test_node2d_transforms();
    test_headless_run();
    test_shape_overlaps();
    test_move_and_slide_lands();
    test_move_and_slide_wall();
    test_one_way_platform();
    test_floating_mode();
    test_layers_and_masks();
    test_area_signals();
    test_camera_and_layers();
    test_parse_values();
    test_load_scene();
    test_scene_errors();
    test_sprite_frames();
    test_sprite_from_scene();
    test_instancing_and_changing_scenes();
    test_scene_tree_pause();
    if (g_failures == 0) {
        std::printf("all engine tests passed\n");
        return 0;
    }
    std::printf("%d check(s) failed\n", g_failures);
    return 1;
}

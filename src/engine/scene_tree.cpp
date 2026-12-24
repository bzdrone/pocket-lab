#include "engine/scene_tree.h"

#include <algorithm>
#include <cmath>

#include "engine/camera_2d.h"
#include "engine/canvas.h"
#include "engine/frame_beat.h"
#include "engine/physics/collision_object_2d.h"
#include "engine/physics/collision_shape_2d.h"
#include "engine/scene_file.h"
#include "engine/state_buffer.h"
#include "engine/trace.h"

#include <cstdio>
#include <fstream>
#include <iterator>

namespace pocket {

namespace {
// Absorbs rounding when elapsed time is an exact multiple of the tick
// length (e.g. 1.0 s at 60 Hz must give 60 ticks, not 59).
constexpr double kTickEpsilon = 1e-9;

void collect_group(Node* node, std::string_view group, std::vector<Node*>& out) {
    if (node->is_in_group(group)) out.push_back(node);
    for (int i = 0; i < node->get_child_count(); ++i) {
        collect_group(node->get_child(i), group, out);
    }
}

void collect_layers(Node* node, std::vector<CanvasLayer*>& out) {
    if (CanvasLayer* layer = node->as_canvas_layer()) out.push_back(layer);
    for (int i = 0; i < node->get_child_count(); ++i) collect_layers(node->get_child(i), out);
}
}  // namespace

SceneTree::SceneTree(int physics_ticks_per_second)
    : root_(std::make_unique<Node>("root")),
      ticks_per_second_(physics_ticks_per_second),
      physics_delta_(1.0 / physics_ticks_per_second) {
    root_->propagate_enter_tree(this);
    root_->propagate_ready();
}

SceneTree::~SceneTree() {
    root_->propagate_exit_tree();
    delete_queue_.clear();
}

void SceneTree::node_entered(Node* node) {
    if (CollisionObject2D* object = node->as_collision_object()) physics_space_.add(object);
    if (Camera2D* camera = node->as_camera2d()) {
        if (camera->enabled && current_camera_ == nullptr) current_camera_ = camera;
    }
}

void SceneTree::node_exiting(Node* node) {
    if (CollisionObject2D* object = node->as_collision_object()) physics_space_.remove(object);
    if (node == current_camera_) current_camera_ = nullptr;
}

bool SceneTree::has_trace_error() const {
    return (sim_trace && sim_trace->has_error()) || (local_trace && local_trace->has_error());
}

int SceneTree::advance(double elapsed) {
    note_frame_beat();
    if (has_trace_error()) return 0;
    if (local_trace) {
        local_trace->set_context(frame_, physics_tick_);
        local_trace->value(elapsed);
        if (local_trace->has_error()) return 0;
    }
    accumulator_ += std::max(0.0, elapsed);
    const uint64_t before = physics_tick_;
    int local_ticks = 0;
    while (accumulator_ + kTickEpsilon >= physics_delta_ &&
           local_ticks < max_physics_steps_per_frame) {
        if (tick_driver) tick_driver->advance_input_tick(*this);
        else step_physics();
        accumulator_ -= physics_delta_;
        ++local_ticks;
        if (has_trace_error()) return static_cast<int>(physics_tick_ - before);
    }
    if (accumulator_ + kTickEpsilon >= physics_delta_) {
        // Hit the cap: drop whole ticks of backlog, keep the fraction.
        accumulator_ = std::fmod(accumulator_ + kTickEpsilon, physics_delta_);
    }
    accumulator_ = std::max(0.0, accumulator_);
    const int steps = static_cast<int>(physics_tick_ - before);

    if (local_trace) {
        local_trace->set_context(frame_, physics_tick_);
        local_trace->value(static_cast<int32_t>(steps));
        if (local_trace->has_error()) return steps;
    }
    const bool frame_paused = paused;
    root_->propagate_process(elapsed, frame_paused);
    flush_deletes();
    apply_pending_scene();
    ++frame_;
    return steps;
}

void SceneTree::step_physics() {
    if (has_trace_error()) return;
    if (sim_trace) sim_trace->set_context(frame_, physics_tick_);
    const bool tick_paused = paused;
    root_->propagate_physics_process(physics_delta_, tick_paused);
    if (!tick_paused) physics_space_.update_areas();
    input_.end_physics_tick();
    flush_deletes();
    ++physics_tick_;
}

void SceneTree::step_predicted() {
    if (!current_scene_ || has_trace_error()) return;
    Trace* trace = sim_trace;
    sim_trace = nullptr;  // only agreed ticks are traced
    predicting_ = true;
    const bool tick_paused = paused;
    current_scene_->propagate_physics_process(physics_delta_, tick_paused);
    if (!tick_paused) physics_space_.update_areas();
    predicting_ = false;
    sim_trace = trace;
    flush_deletes();  // empty unless a violation queued something
    ++physics_tick_;
}

void SceneTree::finish_client_tick() {
    for (Node* child : root_->child_snapshot()) {
        if (child != current_scene_) child->propagate_physics_process(physics_delta_, paused);
    }
    input_.end_physics_tick();
    flush_deletes();
    ++physics_tick_;
}

void SceneTree::step_prediction_group(const std::vector<Node*>& roots, uint64_t tick, double delta) {
    if (paused || roots.empty() || !(delta > 0) || !std::isfinite(delta) || has_trace_error()) return;
    const double fixed = physics_delta_;
    const uint64_t before = physics_tick_;
    Trace* trace = sim_trace;
    sim_trace = nullptr;
    predicting_ = true;
    physics_tick_ = tick;
    physics_delta_ = delta;
    for (Node* node : roots) node->propagate_physics_process(delta, false);
    physics_space_.update_areas();
    physics_delta_ = fixed;
    physics_tick_ = before;
    predicting_ = false;
    sim_trace = trace;
    flush_deletes();
}

bool SceneTree::is_cosmetic(const Node* node) const {
    for (; node && cosmetic_root; node = node->get_parent()) {
        if (node == cosmetic_root) return true;
    }
    return false;
}

void SceneTree::check_tree_change(const Node* node) {
    if (!predicting_ || is_cosmetic(node)) return;
    if (prediction_violations_++ == 0) {
        std::fprintf(stderr, "tick %llu: a predicted tick changed the scene tree at '%s'\n",
                     static_cast<unsigned long long>(physics_tick_), node->get_name().c_str());
    }
}

namespace {
// Nodes in tree order, each with its identity and child count, so a
// restore into a changed tree is detected instead of misread.
void save_node(const Node& node, StateBuffer& out, void (*save)(const Node&, StateBuffer&)) {
    out.put(reinterpret_cast<uintptr_t>(&node));
    out.put(static_cast<uint32_t>(node.get_child_count()));
    save(node, out);
    for (int i = 0; i < node.get_child_count(); ++i) save_node(*node.get_child(i), out, save);
}

bool load_node(Node& node, StateBuffer& in, void (*load)(Node&, StateBuffer&)) {
    uintptr_t id = 0;
    uint32_t children = 0;
    in.get(id);
    in.get(children);
    if (!in.ok() || id != reinterpret_cast<uintptr_t>(&node) ||
        children != static_cast<uint32_t>(node.get_child_count())) {
        return false;
    }
    load(node, in);
    for (int i = 0; i < node.get_child_count(); ++i) {
        if (!load_node(*node.get_child(i), in, load)) return false;
    }
    return in.ok();
}
}  // namespace

void SceneTree::save_state(StateBuffer& out) const {
    out.put(physics_tick_);
    physics_space_.save_state(out);
    if (current_scene_) {
        save_node(*current_scene_, out, [](const Node& n, StateBuffer& b) { n._save_state(b); });
    }
}

bool SceneTree::load_state(StateBuffer& in) {
    in.rewind();
    uint64_t tick = 0;
    in.get(tick);
    if (!physics_space_.load_state(in)) return false;
    const bool ok = !current_scene_ ||
                    load_node(*current_scene_, in, [](Node& n, StateBuffer& b) { n._load_state(b); });
    if (ok && in.ok()) physics_tick_ = tick;
    return ok && in.ok();
}

Transform2D SceneTree::get_canvas_transform() const {
    Transform2D t;
    if (current_camera_) t.origin = -current_camera_->get_screen_origin(viewport_size);
    return t;
}

Vec2 SceneTree::screen_to_world(Vec2 screen) const {
    // The camera only translates (no zoom or rotation yet).
    return screen - get_canvas_transform().origin;
}

void SceneTree::draw(Canvas& canvas) {
    Transform2D world = get_canvas_transform();
    root_->propagate_draw(canvas, world);
    if (debug_collisions) draw_collision_shapes(canvas, world);

    std::vector<CanvasLayer*> layers;
    collect_layers(root_.get(), layers);
    std::stable_sort(layers.begin(), layers.end(),
                     [](const CanvasLayer* a, const CanvasLayer* b) { return a->layer < b->layer; });
    for (CanvasLayer* layer : layers) {
        Transform2D screen;
        screen.origin = layer->offset;
        for (Node* child : layer->child_snapshot()) child->propagate_draw(canvas, screen);
    }
    canvas.set_transform({});
}

void SceneTree::draw_collision_shapes(Canvas& canvas, const Transform2D& world) const {
    for (const CollisionObject2D* object : physics_space_.get_objects()) {
        Color color{80, 140, 255, 255};  // static: blue
        if (object->kind() == CollisionObject2D::Kind::Character) color = {255, 160, 60, 255};
        if (object->kind() == CollisionObject2D::Kind::Area) color = {80, 220, 120, 255};
        Color fill = color;
        fill.a = 50;
        for (const CollisionShape2D* s : object->get_shapes()) {
            if (s->disabled) continue;
            // Collision ignores rotation, so draw at the shape's position only.
            Transform2D t;
            t.origin = world.xform(s->get_global_position());
            canvas.set_transform(t);
            if (s->shape.type == Shape2D::Type::Circle) {
                canvas.fill_circle({}, s->shape.radius, fill);
                canvas.stroke_circle({}, s->shape.radius, color);
            } else {
                Vec2 half = s->shape.size / 2;
                canvas.fill_rect(-half, s->shape.size, fill);
                canvas.stroke_rect(-half, s->shape.size, color);
                if (s->one_way_collision) {
                    canvas.fill_rect(-half - Vec2{0, 1}, {s->shape.size.x, 2},
                                     Color{255, 255, 255, 220});
                }
            }
        }
    }
}

double SceneTree::get_physics_interpolation_fraction() const {
    return std::clamp(accumulator_ / physics_delta_, 0.0, 1.0);
}

std::vector<Node*> SceneTree::get_nodes_in_group(std::string_view group) const {
    std::vector<Node*> out;
    collect_group(root_.get(), group, out);
    return out;
}

void SceneTree::queue_delete(Node* node) { delete_queue_.push_back(node); }

void SceneTree::unqueue_delete(Node* node) {
    delete_queue_.erase(std::remove(delete_queue_.begin(), delete_queue_.end(), node),
                        delete_queue_.end());
}

std::string SceneTree::resolve_path(std::string_view path) const {
    if (path.rfind("res://", 0) == 0) return res_root + "/" + std::string(path.substr(6));
    return std::string(path);
}

std::unique_ptr<Node> SceneTree::instantiate(std::string_view path, SceneError* error) {
    std::string file = resolve_path(path);
    if (!registry) {
        if (error) *error = {file, 0, "no node registry set on the scene tree"};
        return nullptr;
    }
    const std::string* text = nullptr;
    for (const auto& cached : file_cache_) {
        if (cached.path == file) text = &cached.text;
    }
    if (!text) {
        std::ifstream in(file, std::ios::binary);
        if (!in) {
            if (error) *error = {file, 0, "cannot open the file"};
            return nullptr;
        }
        file_cache_.push_back({file, std::string((std::istreambuf_iterator<char>(in)),
                                                 std::istreambuf_iterator<char>())});
        text = &file_cache_.back().text;
    }
    return load_scene(*text, *registry, file, error);
}

bool SceneTree::change_scene_now(std::string_view path, SceneError* error) {
    std::unique_ptr<Node> scene = instantiate(path, error);
    if (!scene) return false;
    if (current_scene_) {
        std::unique_ptr<Node> old = root_->remove_child(current_scene_);
        // `old` is destroyed here, with everything in it.
    }
    paused = false;
    current_scene_path_ = std::string(path);
    current_scene_ = root_->add_child(std::move(scene));
    return true;
}

void SceneTree::change_scene_to_file(std::string_view path) { pending_scene_path_ = std::string(path); }

bool SceneTree::finish_scene_change() {
    if (!is_scene_ready) return true;
    if (!is_scene_ready(pending_scene_path_.empty() ? current_scene_path_ : pending_scene_path_)) return false;
    apply_pending_scene();
    return true;
}

void SceneTree::apply_pending_scene() {
    if (pending_scene_path_.empty()) return;
    if (is_scene_ready && !is_scene_ready(pending_scene_path_)) return;
    std::string path = std::move(pending_scene_path_);
    pending_scene_path_.clear();
    SceneError error;
    if (!change_scene_now(path, &error)) std::fprintf(stderr, "%s\n", error.to_string().c_str());
}

void SceneTree::flush_deletes() {
    // Removing a node takes its queued descendants out of the queue too
    // (see Node::propagate_exit_tree), so always take the front entry.
    while (!delete_queue_.empty()) {
        Node* node = delete_queue_.front();
        Node* parent = node->get_parent();
        std::unique_ptr<Node> owned = parent->remove_child(node);
        // `owned` is destroyed here, along with the node's children.
    }
}

}  // namespace pocket

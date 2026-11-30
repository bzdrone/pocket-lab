#include "engine/scene_tree.h"

#include <algorithm>
#include <cmath>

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

int SceneTree::advance(double elapsed) {
    accumulator_ += std::max(0.0, elapsed);
    int steps = 0;
    while (accumulator_ + kTickEpsilon >= physics_delta_ &&
           steps < max_physics_steps_per_frame) {
        step_physics();
        accumulator_ -= physics_delta_;
        ++steps;
    }
    if (accumulator_ + kTickEpsilon >= physics_delta_) {
        // Hit the cap: drop whole ticks of backlog, keep the fraction.
        accumulator_ = std::fmod(accumulator_ + kTickEpsilon, physics_delta_);
    }
    accumulator_ = std::max(0.0, accumulator_);

    root_->propagate_process(elapsed);
    flush_deletes();
    ++frame_;
    return steps;
}

void SceneTree::step_physics() {
    root_->propagate_physics_process(physics_delta_);
    input_.end_physics_tick();
    flush_deletes();
    ++physics_tick_;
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

#include "engine/node.h"

#include <cassert>

#include "engine/canvas.h"
#include "engine/node2d.h"
#include "engine/scene_tree.h"
#include "engine/value.h"

namespace pocket {

Node::Node(std::string name) : name_(std::move(name)) {}

Node::~Node() = default;

Node* Node::add_child(std::unique_ptr<Node> child) {
    assert(child && "add_child: null child");
    assert(child->parent_ == nullptr && "add_child: node already has a parent");
    if (tree_) tree_->check_tree_change(this);
    Node* raw = child.get();
    raw->parent_ = this;
    children_.push_back(std::move(child));
    if (tree_) {
        raw->propagate_enter_tree(tree_);
        raw->propagate_ready();
    }
    return raw;
}

std::unique_ptr<Node> Node::remove_child(Node* child) {
    for (auto it = children_.begin(); it != children_.end(); ++it) {
        if (it->get() == child) {
            if (tree_) {
                tree_->check_tree_change(this);
                child->propagate_exit_tree();
            }
            std::unique_ptr<Node> owned = std::move(*it);
            children_.erase(it);
            owned->parent_ = nullptr;
            return owned;
        }
    }
    return nullptr;
}

Node* Node::get_child(int index) const {
    if (index < 0 || index >= get_child_count()) return nullptr;
    return children_[static_cast<size_t>(index)].get();
}

Node* Node::get_node(std::string_view path) const {
    const Node* current = this;
    if (!path.empty() && path.front() == '/') {
        if (!tree_) return nullptr;
        current = nullptr;  // the first segment must name the root
        path.remove_prefix(1);
    }
    while (!path.empty()) {
        size_t slash = path.find('/');
        std::string_view part = path.substr(0, slash);
        path = slash == std::string_view::npos ? std::string_view{} : path.substr(slash + 1);
        if (part.empty() || part == ".") continue;

        if (current == nullptr) {
            Node* root = tree_->get_root();
            if (root->get_name() != part) return nullptr;
            current = root;
        } else if (part == "..") {
            current = current->parent_;
            if (!current) return nullptr;
        } else {
            const Node* found = nullptr;
            for (const auto& c : current->children_) {
                if (c->name_ == part) {
                    found = c.get();
                    break;
                }
            }
            if (!found) return nullptr;
            current = found;
        }
    }
    return const_cast<Node*>(current);
}

void Node::add_to_group(std::string_view group) {
    if (!is_in_group(group)) groups_.emplace_back(group);
}

void Node::remove_from_group(std::string_view group) {
    for (auto it = groups_.begin(); it != groups_.end(); ++it) {
        if (*it == group) {
            groups_.erase(it);
            return;
        }
    }
}

bool Node::is_in_group(std::string_view group) const {
    for (const auto& g : groups_) {
        if (g == group) return true;
    }
    return false;
}

void Node::queue_free() {
    // Only nodes inside a tree can be queued; the root cannot be freed.
    if (!tree_ || queued_for_deletion_ || parent_ == nullptr) return;
    tree_->check_tree_change(this);
    queued_for_deletion_ = true;
    tree_->queue_delete(this);
}

bool Node::can_process_when(bool tree_paused) const {
    ProcessMode mode = process_mode;
    const Node* cur = parent_;
    while (mode == ProcessMode::Inherit && cur) {
        mode = cur->process_mode;
        cur = cur->parent_;
    }
    if (mode == ProcessMode::Inherit) mode = ProcessMode::Pausable;
    switch (mode) {
        case ProcessMode::Always: return true;
        case ProcessMode::WhenPaused: return tree_paused;
        case ProcessMode::Pausable:
        case ProcessMode::Inherit: return !tree_paused;
    }
    return !tree_paused;
}

bool Node::can_process() const { return can_process_when(tree_ && tree_->paused); }

bool Node::_set(std::string_view key, const Value& value) {
    if (key == "process_mode") {
        std::string s;
        if (!value.get(&s)) return false;
        if (s == "inherit") {
            process_mode = ProcessMode::Inherit;
            return true;
        }
        if (s == "pausable") {
            process_mode = ProcessMode::Pausable;
            return true;
        }
        if (s == "when_paused") {
            process_mode = ProcessMode::WhenPaused;
            return true;
        }
        if (s == "always") {
            process_mode = ProcessMode::Always;
            return true;
        }
        return false;
    }
    return false;
}

std::vector<Node*> Node::child_snapshot() const {
    std::vector<Node*> out;
    out.reserve(children_.size());
    for (const auto& c : children_) out.push_back(c.get());
    return out;
}

void Node::propagate_enter_tree(SceneTree* tree) {
    tree_ = tree;
    tree->node_entered(this);  // registers physics objects and cameras
    _enter_tree();
    for (Node* c : child_snapshot()) c->propagate_enter_tree(tree);
}

void Node::propagate_ready() {
    for (Node* c : child_snapshot()) c->propagate_ready();
    if (!ready_done_) {
        ready_done_ = true;
        _ready();
    }
}

void Node::propagate_exit_tree() {
    for (Node* c : child_snapshot()) c->propagate_exit_tree();
    _exit_tree();
    tree_->node_exiting(this);
    if (queued_for_deletion_) {
        // A queued node that leaves the tree is no longer the tree's to free.
        tree_->unqueue_delete(this);
        queued_for_deletion_ = false;
    }
    tree_ = nullptr;
}

void Node::propagate_physics_process(double delta, bool tree_paused) {
    if (can_process_when(tree_paused)) _physics_process(delta);
    for (Node* c : child_snapshot()) c->propagate_physics_process(delta, tree_paused);
}

void Node::propagate_process(double delta, bool tree_paused) {
    if (can_process_when(tree_paused)) _process(delta);
    for (Node* c : child_snapshot()) c->propagate_process(delta, tree_paused);
}

void Node::propagate_draw(Canvas& canvas, const Transform2D& parent_transform) {
    if (as_canvas_layer()) return;  // drawn later, in screen space
    Transform2D transform = parent_transform;
    if (Node2D* n = as_node2d()) {
        if (!n->visible) return;
        transform = parent_transform * n->get_draw_transform();
    }
    canvas.set_transform(transform);
    _draw(canvas);
    for (Node* c : child_snapshot()) c->propagate_draw(canvas, transform);
}

}  // namespace pocket

#include "engine/scene_file.h"

#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iterator>

#include "engine/camera_2d.h"
#include "engine/physics/area_2d.h"
#include "engine/physics/character_body_2d.h"
#include "engine/physics/collision_shape_2d.h"
#include "engine/sprite_2d.h"

namespace pocket {

// --- Registry ------------------------------------------------------------

void NodeRegistry::add(std::string name, Factory factory) {
    for (auto& e : entries_) {
        if (e.name == name) {
            e.factory = std::move(factory);
            return;
        }
    }
    entries_.push_back({std::move(name), std::move(factory)});
}

std::unique_ptr<Node> NodeRegistry::create(std::string_view name) const {
    for (const auto& e : entries_) {
        if (e.name == name) return e.factory();
    }
    return nullptr;
}

bool NodeRegistry::has(std::string_view name) const {
    for (const auto& e : entries_) {
        if (e.name == name) return true;
    }
    return false;
}

void register_engine_types(NodeRegistry& registry) {
    registry.add<Node>("Node");
    registry.add<Node2D>("Node2D");
    registry.add<StaticBody2D>("StaticBody2D");
    registry.add<CharacterBody2D>("CharacterBody2D");
    registry.add<Area2D>("Area2D");
    registry.add<CollisionShape2D>("CollisionShape2D");
    registry.add<Camera2D>("Camera2D");
    registry.add<CanvasLayer>("CanvasLayer");
    registry.add<Sprite2D>("Sprite2D");
}

std::string SceneError::to_string() const {
    std::string out = source;
    if (line > 0) out.append(":").append(std::to_string(line));
    out.append(": ").append(message);
    return out;
}

// --- Values --------------------------------------------------------------

namespace {

std::string_view trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
    return s;
}

bool is_number_char(char c) {
    return (c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.' || c == 'e' || c == 'E';
}

bool parse_number(std::string_view text, double* out) {
    text = trim(text);
    if (text.empty()) return false;
    for (char c : text) {
        if (!is_number_char(c)) return false;
    }
    std::string s(text);
    char* end = nullptr;
    double v = std::strtod(s.c_str(), &end);
    if (end != s.c_str() + s.size() || !std::isfinite(v)) return false;
    *out = v;
    return true;
}

// A double-quoted string with \" \\ \n \t escapes. `text` must be the
// whole quoted string.
bool parse_string(std::string_view text, std::string* out, std::string* error) {
    if (text.size() < 2 || text.front() != '"' || text.back() != '"') {
        *error = "expected a quoted string";
        return false;
    }
    std::string s;
    for (size_t i = 1; i + 1 < text.size(); ++i) {
        char c = text[i];
        if (c == '"') {
            *error = "unescaped quote inside a string";
            return false;
        }
        if (c == '\\') {
            if (i + 2 >= text.size()) {
                *error = "string ends with a backslash";
                return false;
            }
            char n = text[++i];
            if (n == 'n') s += '\n';
            else if (n == 't') s += '\t';
            else if (n == '"' || n == '\\') s += n;
            else {
                *error = std::string("unknown escape \\") + n;
                return false;
            }
        } else {
            s += c;
        }
    }
    *out = std::move(s);
    return true;
}

bool parse_args(std::string_view text, std::vector<double>* out, std::string* error) {
    out->clear();
    if (trim(text).empty()) return true;
    while (true) {
        size_t comma = text.find(',');
        std::string_view part = text.substr(0, comma);
        double v = 0;
        if (!parse_number(part, &v)) {
            *error = "expected a number, got '" + std::string(trim(part)) + "'";
            return false;
        }
        out->push_back(v);
        if (comma == std::string_view::npos) return true;
        text.remove_prefix(comma + 1);
    }
}

uint8_t channel(double v) { return static_cast<uint8_t>(std::lround(v)); }

}  // namespace

bool parse_value(std::string_view text, Value* out, std::string* error) {
    text = trim(text);
    if (text.empty()) {
        *error = "missing value";
        return false;
    }
    Value v;
    if (text == "true" || text == "false") {
        v.type = Value::Type::Bool;
        v.boolean = text == "true";
    } else if (text.front() == '"') {
        v.type = Value::Type::String;
        if (!parse_string(text, &v.string, error)) return false;
    } else if ((text.front() >= 'A' && text.front() <= 'Z') || (text.front() >= 'a' && text.front() <= 'z')) {
        size_t open = text.find('(');
        if (open == std::string_view::npos || text.back() != ')') {
            *error = "expected Name(...), got '" + std::string(text) + "'";
            return false;
        }
        std::string_view name = trim(text.substr(0, open));
        std::vector<double> args;
        if (!parse_args(text.substr(open + 1, text.size() - open - 2), &args, error)) return false;
        auto need = [&](size_t lo, size_t hi) {
            if (args.size() >= lo && args.size() <= hi) return true;
            *error = std::string(name) + " takes " + std::to_string(lo) +
                     (hi > lo ? " or " + std::to_string(hi) : "") + " numbers, got " +
                     std::to_string(args.size());
            return false;
        };
        if (name == "Vector2") {
            if (!need(2, 2)) return false;
            v.type = Value::Type::Vector2;
            v.vector = {static_cast<real_t>(args[0]), static_cast<real_t>(args[1])};
        } else if (name == "Color8" || name == "Color") {
            if (!need(3, 4)) return false;
            bool eight = name == "Color8";
            double max = eight ? 255 : 1;
            for (double a : args) {
                if (a < 0 || a > max) {
                    *error = std::string(name) + " channels must be between 0 and " + (eight ? "255" : "1");
                    return false;
                }
            }
            double k = eight ? 1 : 255;
            v.type = Value::Type::Color;
            v.color = {channel(args[0] * k), channel(args[1] * k), channel(args[2] * k),
                       args.size() == 4 ? channel(args[3] * k) : uint8_t{255}};
        } else if (name == "Rectangle") {
            if (!need(2, 2)) return false;
            if (args[0] <= 0 || args[1] <= 0) {
                *error = "Rectangle needs a positive width and height";
                return false;
            }
            v.type = Value::Type::Shape;
            v.shape = Shape2D::rectangle({static_cast<real_t>(args[0]), static_cast<real_t>(args[1])});
        } else if (name == "Circle") {
            if (!need(1, 1)) return false;
            if (args[0] <= 0) {
                *error = "Circle needs a positive radius";
                return false;
            }
            v.type = Value::Type::Shape;
            v.shape = Shape2D::circle(static_cast<real_t>(args[0]));
        } else {
            *error = "unknown value type '" + std::string(name) + "'";
            return false;
        }
    } else {
        v.type = Value::Type::Number;
        if (!parse_number(text, &v.number)) {
            *error = "cannot read '" + std::string(text) + "' as a value";
            return false;
        }
    }
    *out = std::move(v);
    return true;
}

// --- Scenes --------------------------------------------------------------

namespace {

// Drops a ';' comment, ignoring semicolons inside strings.
std::string_view strip_comment(std::string_view line) {
    bool in_string = false;
    for (size_t i = 0; i < line.size(); ++i) {
        char c = line[i];
        if (c == '\\' && in_string) {
            ++i;
        } else if (c == '"') {
            in_string = !in_string;
        } else if (c == ';' && !in_string) {
            return line.substr(0, i);
        }
    }
    return line;
}

struct Header {
    std::string kind;  // "scene" or "node"
    std::vector<std::pair<std::string, std::string>> attributes;

    const std::string* get(std::string_view key) const {
        for (const auto& a : attributes) {
            if (a.first == key) return &a.second;
        }
        return nullptr;
    }
};

// Parses `[kind key="value" key=value ...]`.
bool parse_header(std::string_view text, Header* out, std::string* error) {
    if (text.size() < 2 || text.back() != ']') {
        *error = "a section header must end with ']'";
        return false;
    }
    text = trim(text.substr(1, text.size() - 2));
    size_t space = text.find_first_of(" \t");
    out->kind = std::string(text.substr(0, space));
    text = space == std::string_view::npos ? std::string_view{} : trim(text.substr(space));
    while (!text.empty()) {
        size_t eq = text.find('=');
        if (eq == std::string_view::npos) {
            *error = "expected key=value in the section header";
            return false;
        }
        std::string key(trim(text.substr(0, eq)));
        text = trim(text.substr(eq + 1));
        std::string value;
        if (!text.empty() && text.front() == '"') {
            size_t close = 1;
            while (close < text.size() && text[close] != '"') close += text[close] == '\\' ? 2 : 1;
            if (close >= text.size()) {
                *error = "unterminated string in the section header";
                return false;
            }
            if (!parse_string(text.substr(0, close + 1), &value, error)) return false;
            text = trim(text.substr(close + 1));
        } else {
            size_t end = text.find_first_of(" \t");
            value = std::string(text.substr(0, end));
            text = end == std::string_view::npos ? std::string_view{} : trim(text.substr(end));
        }
        out->attributes.emplace_back(std::move(key), std::move(value));
    }
    return true;
}

}  // namespace

std::unique_ptr<Node> load_scene(std::string_view text, const NodeRegistry& registry,
                                 std::string_view source, SceneError* error) {
    std::unique_ptr<Node> root;
    Node* current = nullptr;
    std::string current_type;
    int line_number = 0;

    auto fail = [&](std::string message) -> std::unique_ptr<Node> {
        if (error) *error = {std::string(source), line_number, std::move(message)};
        return nullptr;
    };

    while (!text.empty()) {
        ++line_number;
        size_t newline = text.find('\n');
        std::string_view line = text.substr(0, newline);
        text = newline == std::string_view::npos ? std::string_view{} : text.substr(newline + 1);
        line = trim(strip_comment(line));
        if (line.empty()) continue;

        std::string message;
        if (line.front() == '[') {
            Header header;
            if (!parse_header(line, &header, &message)) return fail(message);
            if (header.kind == "scene") {
                if (root) return fail("[scene] must come before any [node]");
                const std::string* format = header.get("format");
                if (format && *format != "1") return fail("unsupported scene format " + *format);
                continue;
            }
            if (header.kind != "node") return fail("unknown section [" + header.kind + "]");

            const std::string* name = header.get("name");
            const std::string* type = header.get("type");
            const std::string* parent = header.get("parent");
            if (!name || name->empty()) return fail("a node needs a name");
            if (!type) return fail("node '" + *name + "' needs a type");
            std::unique_ptr<Node> node = registry.create(*type);
            if (!node) return fail("unknown node type '" + *type + "'");
            node->set_name(*name);

            if (!parent) {
                if (root) return fail("node '" + *name + "' needs a parent: only the first node is the root");
                root = std::move(node);
                current = root.get();
            } else {
                if (!root) return fail("the first node must be the root (no parent)");
                Node* parent_node = *parent == "." ? root.get() : root->get_node(*parent);
                if (!parent_node) {
                    return fail("parent '" + *parent + "' not found (parents must come before children)");
                }
                current = parent_node->add_child(std::move(node));
            }
            current_type = *type;
            continue;
        }

        size_t eq = line.find('=');
        if (eq == std::string_view::npos) return fail("expected 'key = value' or a [section]");
        if (!current) return fail("property before any [node]");
        std::string key(trim(line.substr(0, eq)));
        std::string_view value_text = trim(line.substr(eq + 1));
        Value value;
        if (!parse_value(value_text, &value, &message)) return fail(key + ": " + message);
        if (!current->set(key, value)) {
            return fail(current_type + " '" + current->get_name() + "' has no property '" + key +
                        "' that takes " + std::string(value_text));
        }
    }
    if (!root) {
        line_number = 0;
        return fail("no nodes in the scene");
    }
    return root;
}

std::unique_ptr<Node> load_scene_file(const std::string& path, const NodeRegistry& registry,
                                      SceneError* error) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        if (error) *error = {path, 0, "cannot open the file"};
        return nullptr;
    }
    std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    return load_scene(text, registry, path, error);
}

}  // namespace pocket

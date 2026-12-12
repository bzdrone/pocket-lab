#pragma once

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace pocket {

// A small JSON reader for service responses, and quoting for the request
// bodies the game builds itself. Enough for the game services backend's replies, not a
// general JSON library.
class JsonValue {
public:
    enum class Kind { Null, Bool, Number, String, Array, Object };

    Kind kind = Kind::Null;
    bool boolean = false;
    double number = 0;
    std::string text;
    std::vector<JsonValue> items;
    std::vector<std::pair<std::string, JsonValue>> members;

    bool is_object() const { return kind == Kind::Object; }
    // The member named `key` of an object, or nullptr.
    const JsonValue* get(std::string_view key) const;
    // The string member `key`, or "" if it is missing or not a string.
    std::string get_string(std::string_view key) const;
    // The number member `key`, or `fallback`.
    double get_number(std::string_view key, double fallback = 0) const;
};

// Parses one JSON document. Returns false on any syntax error, trailing
// text, or nesting deeper than 16 levels.
bool parse_json(std::string_view text, JsonValue* out);

// `text` as a JSON string literal, quotes included.
std::string quote_json(std::string_view text);

}  // namespace pocket

#include "engine/value.h"

#include <cmath>

namespace pocket {

bool Value::get(bool* out) const {
    if (type != Type::Bool) return false;
    *out = boolean;
    return true;
}

bool Value::get(real_t* out) const {
    if (type != Type::Number) return false;
    *out = static_cast<real_t>(number);
    return true;
}

bool Value::get(double* out) const {
    if (type != Type::Number) return false;
    *out = number;
    return true;
}

bool Value::get(int* out) const {
    if (type != Type::Number || number != std::floor(number)) return false;
    *out = static_cast<int>(number);
    return true;
}

bool Value::get(uint32_t* out) const {
    if (type != Type::Number || number != std::floor(number) || number < 0 || number > 4294967295.0) {
        return false;
    }
    *out = static_cast<uint32_t>(number);
    return true;
}

bool Value::get(std::string* out) const {
    if (type != Type::String) return false;
    *out = string;
    return true;
}

bool Value::get(Vec2* out) const {
    if (type != Type::Vector2) return false;
    *out = vector;
    return true;
}

bool Value::get(Color* out) const {
    if (type != Type::Color) return false;
    *out = color;
    return true;
}

bool Value::get(Shape2D* out) const {
    if (type != Type::Shape) return false;
    *out = shape;
    return true;
}

}  // namespace pocket

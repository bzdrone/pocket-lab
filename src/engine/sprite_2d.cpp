#include "engine/sprite_2d.h"

#include "engine/value.h"

namespace pocket {

void Sprite2D::_draw(Canvas& canvas) {
    if (texture.empty() || hframes < 1 || vframes < 1) return;
    Vec2 size = canvas.get_texture_size(texture);
    if (size == Vec2{}) return;
    Vec2 cell{size.x / static_cast<real_t>(hframes), size.y / static_cast<real_t>(vframes)};
    int count = hframes * vframes;
    int f = ((frame % count) + count) % count;
    Vec2 source{cell.x * static_cast<real_t>(f % hframes), cell.y * static_cast<real_t>(f / hframes)};
    Vec2 top_left = (centered ? -cell / 2 : Vec2{}) + offset;
    canvas.draw_texture_region(texture, source, cell, top_left, cell, modulate);
}

bool Sprite2D::_set(std::string_view key, const Value& value) {
    if (key == "texture") return value.get(&texture);
    if (key == "hframes") return value.get(&hframes) && hframes >= 1;
    if (key == "vframes") return value.get(&vframes) && vframes >= 1;
    if (key == "frame") return value.get(&frame);
    if (key == "centered") return value.get(&centered);
    if (key == "offset") return value.get(&offset);
    if (key == "modulate") return value.get(&modulate);
    return Node2D::_set(key, value);
}

}  // namespace pocket

#pragma once

#include <algorithm>

namespace pocket {

// One window's place in a grid of `count` windows sharing a display:
// two sit side by side, three or four in two rows. Zero means not tiled.
struct WindowTile {
    static constexpr int kMax = 4;
    int number = 0;  // from 1, left to right then down
    int count = 0;
};

struct WindowRect {
    int x = 0, y = 0, width = 0, height = 0;
};

struct WindowBorders {
    int left = 0, top = 0, right = 0, bottom = 0;
};

// Reads "K/N". False unless 1 <= K <= N <= kMax.
inline bool parse_window_tile(const char* text, WindowTile* out) {
    if (!text[0] || text[1] != '/' || !text[2] || text[3]) return false;
    const WindowTile tile{text[0] - '0', text[2] - '0'};
    if (tile.number < 1 || tile.number > tile.count || tile.count > WindowTile::kMax) return false;
    *out = tile;
    return true;
}

// Where the inside of the window goes (without its borders), as SDL places
// windows. The windows are packed from the upper left of `usable`, the
// display without the taskbar, kGap apart and from its edges, which leaves
// the rest of the display free. Each has the given size, so the picture
// isn't scaled, or the largest of that shape that fits.
inline WindowRect place_window(WindowRect usable, WindowTile tile, WindowBorders borders,
                               int width, int height) {
    constexpr int kGap = 8;  // Windows' invisible resize borders add to it
    const int columns = tile.count > 1 ? 2 : 1;
    const int rows = tile.count > 2 ? 2 : 1;
    const int border_x = borders.left + borders.right;
    const int border_y = borders.top + borders.bottom;
    const int room_x = std::max(1, (usable.width - kGap * (columns + 1)) / columns - border_x);
    const int room_y = std::max(1, (usable.height - kGap * (rows + 1)) / rows - border_y);
    WindowRect r;
    r.width = std::min({width, room_x, std::max(1, room_y * width / height)});
    r.height = std::min(room_y, std::max(1, r.width * height / width));
    r.x = usable.x + kGap + borders.left + (tile.number - 1) % columns * (r.width + border_x + kGap);
    r.y = usable.y + kGap + borders.top + (tile.number - 1) / columns * (r.height + border_y + kGap);
    return r;
}

}  // namespace pocket

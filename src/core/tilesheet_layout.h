#ifndef SPACETRAVELLER_TILESHEET_LAYOUT_H
#define SPACETRAVELLER_TILESHEET_LAYOUT_H

#include <godot_cpp/variant/rect2.hpp>
#include <godot_cpp/variant/vector2i.hpp>

namespace godot::TilesheetLayout {

// Size in pixels of one sprite on the current tilesheet. Sprites are always drawn
// at the renderers' TILE_SIZE, so this changes the detail, not the size on screen.
inline int sprite_size = 12;

// People made of layers have larger frames, with room for hair around the body.
inline int person_size = 12;

// Sprites sit in a grid with a 1 pixel gap around each of them.
inline Rect2 grid_region(const Vector2i& p_atlas, int p_size) {
    return Rect2(1 + p_atlas.x * (p_size + 1), 1 + p_atlas.y * (p_size + 1), p_size, p_size);
}

inline Rect2 sprite_region(const Vector2i& p_atlas) {
    return grid_region(p_atlas, sprite_size);
}

inline Rect2 person_region(const Vector2i& p_atlas) {
    return grid_region(p_atlas, person_size);
}

}

#endif // SPACETRAVELLER_TILESHEET_LAYOUT_H

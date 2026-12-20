#ifndef SPACETRAVELLER_TILESHEET_LAYOUT_H
#define SPACETRAVELLER_TILESHEET_LAYOUT_H

#include <godot_cpp/variant/rect2.hpp>
#include <godot_cpp/variant/vector2i.hpp>

namespace godot::TilesheetLayout {

// Size in pixels of one sprite on the current tilesheet. Sprites are always drawn
// at the renderers' TILE_SIZE, so this changes the detail, not the size on screen.
inline int sprite_size = 12;

// Sprites sit in a grid with a 1 pixel gap around each of them.
inline Rect2 sprite_region(const Vector2i& p_atlas) {
    return Rect2(
        1 + p_atlas.x * (sprite_size + 1),
        1 + p_atlas.y * (sprite_size + 1),
        sprite_size,
        sprite_size
    );
}

}

#endif // SPACETRAVELLER_TILESHEET_LAYOUT_H

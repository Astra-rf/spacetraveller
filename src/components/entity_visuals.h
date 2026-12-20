#ifndef SPACETRAVELLER_ENTITY_VISUALS_H
#define SPACETRAVELLER_ENTITY_VISUALS_H

#include <cstdint>
#include <godot_cpp/variant/vector2i.hpp>

namespace godot {

struct EntityVisualAtlas {
    uint16_t x = 0;
    uint16_t y = 0;
};

namespace EntityVisuals {

inline EntityVisualAtlas resolve_atlas(
    uint16_t standing_x,
    uint16_t standing_y,
    const Vector2i& downed_atlas,
    bool downed
) {
    if (!downed || downed_atlas.x < 0 || downed_atlas.y < 0) {
        return EntityVisualAtlas{standing_x, standing_y};
    }
    return EntityVisualAtlas{
        static_cast<uint16_t>(downed_atlas.x),
        static_cast<uint16_t>(downed_atlas.y)
    };
}

}

}

#endif // SPACETRAVELLER_ENTITY_VISUALS_H

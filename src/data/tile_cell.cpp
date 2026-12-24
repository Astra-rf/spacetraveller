#include "tile_cell.h"
#include "tile_db.h"

namespace godot {

namespace {

bool bears_objects(uint16_t p_ground) {
    const TileInfo* info = TileDb::get_singleton()->get_tile_info(p_ground);
    return info && info->bears_objects;
}

}

TileCell& TileCell::place(uint16_t p_tile_id) {
    const TileInfo* info = TileDb::get_singleton()->get_tile_info(p_tile_id);
    if (info && info->is_object) {
        object = p_tile_id;
        return *this;
    }
    ground = p_tile_id;
    if (ground != 0 && !bears_objects(ground)) object = 0;
    return *this;
}

TileCell TileCell::over(const TileCell& p_below) const {
    if (ground != 0) return *this;
    return {p_below.ground, object != 0 && bears_objects(p_below.ground) ? object : p_below.object};
}

}

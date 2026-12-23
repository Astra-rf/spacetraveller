#ifndef SPACETRAVELLER_FAST_MAP_RENDERER_H
#define SPACETRAVELLER_FAST_MAP_RENDERER_H

#include <godot_cpp/classes/image_texture.hpp>
#include <godot_cpp/classes/node2d.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/rid.hpp>
#include <godot_cpp/variant/vector2i.hpp>
#include <unordered_map>
#include "core/world_coords.h"

namespace godot {

// Draws whole regions as blocks of colour, one pixel per chunk, one canvas item per region.
class FastMapRenderer : public Node2D {
    GDCLASS(FastMapRenderer, Node2D)

private:
    static const int TILE_SIZE = 12;

    struct DrawnRegion {
        RID rid;
        Ref<ImageTexture> texture;
    };

    std::unordered_map<uint64_t, DrawnRegion> regions;

protected:
    static void _bind_methods();

public:
    FastMapRenderer();
    ~FastMapRenderer();

    void clear();
    void set_region(const Vector2i& p_region, const PackedInt32Array& p_chunks);
    bool has_region(const Vector2i& p_region) const;

    static int get_tile_size() { return TILE_SIZE; }
};

}

#endif // SPACETRAVELLER_FAST_MAP_RENDERER_H

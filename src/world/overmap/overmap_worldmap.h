#ifndef SPACETRAVELLER_OVERMAP_WORLDMAP_H
#define SPACETRAVELLER_OVERMAP_WORLDMAP_H

#include "world/overmap/overmap_types.h"

#include <array>
#include <cstdint>
#include <vector>

// A picture of the whole world, one pixel per coarse drainage cell: sea by depth, lakes, land by
// biome with hill shading, and rivers.
namespace overmap {

class Hydrology;
class Rivers;

struct WorldMap {
    int x0, y0; // world chunk of the top-left pixel
    int cell;   // chunks per pixel
    int w, h;
    std::vector<uint8_t> rgb;
};

// p_type_colours holds the map colour of every Type.
WorldMap paint_world_map(const Hydrology& p_hydrology, const Rivers& p_rivers, const std::vector<Type>& p_cell_biomes,
        const std::vector<std::array<uint8_t, 3>>& p_type_colours);

}

#endif

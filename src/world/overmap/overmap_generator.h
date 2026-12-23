#ifndef SPACETRAVELLER_OVERMAP_GENERATOR_H
#define SPACETRAVELLER_OVERMAP_GENERATOR_H

#include "world/overmap/overmap_climate.h"
#include "world/overmap/overmap_ground.h"
#include "world/overmap/overmap_hydrology.h"
#include "world/overmap/overmap_places.h"
#include "world/overmap/overmap_rivers.h"
#include "world/overmap/overmap_roads.h"
#include "world/overmap/overmap_sites.h"
#include "world/overmap/overmap_terrain.h"
#include "world/overmap/overmap_towns.h"
#include "world/overmap/overmap_types.h"
#include "world/overmap/overmap_wild.h"
#include "world/overmap/overmap_worldmap.h"

#include <cstdint>
#include <vector>

// The overmap: one continent per seed. Regions match the game's, 256 x 256 chunks each.
namespace overmap {

class OvermapGenerator {
public:
    explicit OvermapGenerator(uint32_t p_seed);

    // Row-major chunk types of one region; r_land, when given, gets the wild land under rivers, oxbows,
    // bridges, country paths and farmland, and NONE everywhere else.
    std::vector<Type> generate_region(int p_region_x, int p_region_y, std::vector<Type>* r_land = nullptr);
    void carve_channels(int p_chunk_x, int p_chunk_y, std::vector<uint8_t>& r_tiles) const { rivers.carve(p_chunk_x, p_chunk_y, r_tiles); }
    // The city nearest the middle of the world, where the player starts.
    const Site* start_site() const { return settlements.start_site(); }
    const std::vector<Site>& sites() const { return settlements.sites(); }
    const std::vector<Road>& road_list() const { return roads.roads(); }
    WorldMap world_map(const std::vector<std::array<uint8_t, 3>>& p_type_colours) const {
        return paint_world_map(hydrology, rivers, cell_biomes, p_type_colours);
    }

private:
    Terrain terrain;
    PlateClimate climate;
    Hydrology hydrology;
    Rivers rivers;
    Ground ground;
    std::vector<Type> cell_biomes;
    Settlements settlements;
    RoadNetwork roads;
    Towns towns;
    Places places;
    WildSites wild;

};

}

#endif

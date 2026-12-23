#ifndef SPACETRAVELLER_OVERMAP_GROUND_H
#define SPACETRAVELLER_OVERMAP_GROUND_H

#include "world/overmap/overmap_biomes.h"
#include "world/overmap/overmap_rivers.h"

#include <cstdint>
#include <unordered_map>
#include <vector>

// The finished ground at any world chunk, for whatever is built on it: height with river valleys
// carved, the water a road would meet, and the site a biome would grow on.
namespace overmap {

class Hydrology;
class PlateClimate;
class Terrain;

enum class RoadWater : uint8_t {
    NONE,
    BROOK,
    WIDE,
    FORD,
    WATERFALL,
    OXBOW,
    SEA, // sea or lake
};

struct RoadGround {
    double e;
    RoadWater water;
    double wet; // 1 in a channel or at a delta's apex, fading out across the floodplain
};

class Ground {
public:
    Ground(const Terrain& p_terrain, const PlateClimate& p_climate, const Hydrology& p_hydrology, const Rivers& p_rivers);

    RiverSample sample(int x, int y);
    double height(int x, int y) { return sample(x, y).e; }
    // Height before river valleys are carved.
    double raw_height(double x, double y) const;
    bool under_water(int x, int y, double e) const;
    double lake_level(int x, int y) const;
    // Read between points of a 3-chunk lattice unless exact, except along shores.
    RoadGround road(int x, int y, bool p_exact = false);
    BiomeSite site(int x, int y);

private:
    struct Point {
        float e, wet;
    };

    const Terrain& terrain;
    const PlateClimate& climate;
    const Hydrology& hydrology;
    const Rivers& rivers;
    Rivers::Sampler sampler;
    std::unordered_map<int64_t, Point> lattice;
    std::unordered_map<int64_t, std::vector<RoadWater>> river_water;

    Point point(int x, int y);
    RoadWater river_water_at(int x, int y);
};

inline int64_t pack_xy(int64_t x, int64_t y) {
    return (x + (1 << 30)) * (int64_t(1) << 31) + (y + (1 << 30));
}

}

#endif

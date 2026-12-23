#ifndef SPACETRAVELLER_OVERMAP_HYDROLOGY_H
#define SPACETRAVELLER_OVERMAP_HYDROLOGY_H

#include "world/overmap/overmap_climate.h"
#include "world/overmap/overmap_types.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

// Coarse drainage, erosion and lakes over the plate, built once per seed.
namespace overmap {

class Rivers;
class Terrain;
struct WorldMap;

enum class Water : uint8_t {
    NONE,
    SEA,
    LAKE,
};

class Hydrology {
public:
    static constexpr int CELL = 16;
    static constexpr double CELL_KM2 = (CELL * 24 / 1000.0) * (CELL * 24 / 1000.0);

    Hydrology(const Terrain& p_terrain, const PlateClimate& p_climate);

    double erosion_at(double x, double y) const { return sample(erosion, x, y); }
    double rainfall_at(double x, double y) const { return std::max(0.0, sample(climate.precip, x, y)); }
    double flow_km2(double x, double y) const;
    // Water surface of the highest lake around a chunk, or -infinity.
    double lake_level(double x, double y) const;
    Water water_at(double x, double y, double e) const;
    // A rough biome for every land cell from its own climate and slope, NONE elsewhere.
    std::vector<Type> cell_biomes(uint32_t p_seed) const;
    double cell_elevation(int p_cell) const { return elev[p_cell]; }

private:
    friend class Rivers;
    friend class Settlements;
    friend class RoadNetwork;
    friend WorldMap paint_world_map(const Hydrology& p_hydrology, const Rivers& p_rivers, const std::vector<Type>& p_cell_biomes,
            const std::vector<std::array<uint8_t, 3>>& p_type_colours);

    int x0 = 0, y0 = 0, w = 0, h = 0;
    std::vector<uint8_t> in_zone, sea;
    std::vector<float> base, elev, erosion, filled, acc;
    std::vector<int> parent, order;
    int count = 0;
    std::vector<int> lake_id;
    std::vector<double> lake_levels;
    GridClimate climate;

    template <typename Fn>
    void neighbours(int i, Fn fn) const;
    void route(const std::vector<float>& z);
    void accumulate(const std::vector<float>& rain);
    void erode(std::vector<float>& z, const std::vector<float>& rain);
    double sample(const std::vector<float>& values, double x, double y) const;
    double cell_x(int i) const { return x0 + (i % w) * CELL + CELL / 2.0; }
    double cell_y(int i) const { return y0 + (i / w) * CELL + CELL / 2.0; }
    int nearest_cell_x(double x) const;
    int nearest_cell_y(double y) const;
};

}

#endif

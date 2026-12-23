#ifndef SPACETRAVELLER_OVERMAP_TERRAIN_H
#define SPACETRAVELLER_OVERMAP_TERRAIN_H

#include <cstdint>
#include <vector>

// World elevation over one plate surrounded by sea. Coordinates are world chunks.
namespace overmap {

class Terrain {
public:
    explicit Terrain(uint32_t p_seed);

    uint32_t seed() const { return world_seed; }
    // Warped distance in chunks to the plate's border; negative outside it.
    double edge_at(double x, double y) const;
    // 0 is sea level, about 1 the high peaks, down to -0.6 on the ocean floor.
    double elevation_at(double x, double y) const;

private:
    struct Side {
        double nx, ny, d;
    };

    uint32_t world_seed;
    std::vector<Side> plate_sides;

    double land_at(double x, double y, double wx, double wy) const;
};

}

#endif

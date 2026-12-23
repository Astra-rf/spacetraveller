#ifndef SPACETRAVELLER_OVERMAP_PLACES_H
#define SPACETRAVELLER_OVERMAP_PLACES_H

#include "world/overmap/overmap_types.h"

#include <cstdint>
#include <unordered_map>
#include <vector>

// Every settlement is built once, on a grid of its own with its site in the middle: the water and
// roads of the world, then streets and buildings, then farmland. Regions copy the part that lies on
// them, so a settlement looks the same from every side, also across region borders.
namespace overmap {

class Grid;
class Ground;
class RoadNetwork;
class Towns;
struct Site;

class Places {
public:
    Places(uint32_t p_seed, Ground& p_ground, const std::vector<Site>& p_sites, RoadNetwork& p_roads, Towns& p_towns);

    // Copies every settlement that reaches onto a grid whose corner is the world chunk (ox, oy).
    void place(Grid& r_grid, int p_ox, int p_oy);

private:
    struct Built {
        int ox, oy, size;
        std::vector<Type> c, world; // world: what was there before the settlement
    };

    uint32_t seed;
    Ground& ground;
    const std::vector<Site>& sites;
    RoadNetwork& roads;
    Towns& towns;
    std::unordered_map<const Site*, Built> built;

    const Built& build(const Site& p_site);
};

}

#endif

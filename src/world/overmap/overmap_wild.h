#ifndef SPACETRAVELLER_OVERMAP_WILD_H
#define SPACETRAVELLER_OVERMAP_WILD_H

#include "world/overmap/overmap_types.h"

#include <array>
#include <cstdint>
#include <unordered_map>
#include <vector>

// What lies out in the wilds: small bandit camps hidden beside the roads, and cave, crypt and mine
// entrances where the ground suits them. All of it follows from the seed alone, so regions agree
// at their borders.
namespace overmap {

class Grid;
class Ground;
class RoadNetwork;
class Towns;
struct Site;

class WildSites {
public:
    WildSites(uint32_t p_seed, Ground& p_ground, const std::vector<Site>& p_sites, RoadNetwork& p_roads, Towns& p_towns);

    // Both take only free chunks of a grid whose corner is the world chunk (ox, oy).
    void place_road_camps(Grid& r_grid, int p_ox, int p_oy);
    void place_entrances(Grid& r_grid, int p_ox, int p_oy);

private:
    struct RoadCamp {
        bool found;
        Type type;
        int x, y; // its corner
        std::vector<std::array<int, 2>> path;
    };

    uint32_t seed;
    Ground& ground;
    const std::vector<Site>& sites;
    RoadNetwork& roads;
    Towns& towns;
    std::unordered_map<int64_t, RoadCamp> camps;

    const RoadCamp& road_camp(size_t p_road, int p_k);
};

}

#endif

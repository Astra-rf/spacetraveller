#ifndef SPACETRAVELLER_OVERMAP_ROADS_H
#define SPACETRAVELLER_OVERMAP_ROADS_H

#include "world/overmap/overmap_ground.h"
#include "world/overmap/overmap_types.h"

#include <array>
#include <cstdint>
#include <functional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// The road network of the whole world. It is planned once on the coarse drainage grid: stone roads
// join the cities and large towns of each landmass, dirt roads reach every other town and village,
// shortcuts link neighbours that are far apart by road, and trails lead to barbarians and bandits.
// Each planned road is laid chunk by chunk the first time a region needs it.
namespace overmap {

class Grid;
class Hydrology;
class Rivers;
class Towns;
struct Site;

enum class RoadKind : uint8_t {
    NONE,
    TRAIL,
    DIRT,
    STONE,
};

struct Road {
    RoadKind kind;
    std::vector<int> cells;                  // coarse cells from end to end
    std::vector<std::array<double, 2>> pts;  // its smooth line, in world chunks
    std::array<double, 4> box;               // x0, y0, x1, y1 of pts
};

class RoadNetwork {
public:
    RoadNetwork(uint32_t p_seed, const Hydrology& p_hydrology, const Rivers& p_rivers, Ground& p_ground,
        const std::vector<Site>& p_sites, const std::vector<Type>& p_cell_biomes);

    struct Tile {
        int x, y;
        Type type;
    };

    const std::vector<Road>& roads() const { return list; }
    // The chunks of one road, in order, laid the first time it is asked for.
    const std::vector<Tile>& route(size_t p_road, Towns& r_towns);
    // Draws every road that reaches a grid whose corner is the world chunk (ox, oy). Where roads
    // share a chunk the better one wins.
    void draw(Grid& r_grid, int p_ox, int p_oy, Towns& r_towns);

private:
    struct Step {
        int x, y;
        RoadWater water;
    };
    struct Network;

    uint32_t seed;
    const Hydrology& hydrology;
    Ground& ground;
    const std::vector<Site>& sites;
    std::vector<Road> list;
    std::unordered_map<int, std::array<int, 2>> nodes;
    std::unordered_set<int> site_cells;
    std::vector<const Site*> towns;
    std::unordered_map<size_t, std::vector<Tile>> routes;

    void plan(const Rivers& p_rivers, const std::vector<Type>& p_cell_biomes);
    void add_shortcuts(Network& r_net, const std::vector<const Site*>& p_civil, const std::function<bool(const Site*)>& p_stone);
    void trace(const std::vector<uint8_t>& p_links);

    std::array<int, 2> node(int p_cell, double px, double py, bool p_site);
    std::vector<std::array<double, 2>> bend(std::vector<std::array<double, 2>> p_line, RoadKind p_kind) const;
    std::vector<Step> cheapest(const std::vector<std::array<double, 2>>& p_line, RoadKind p_kind, std::array<int, 2> p_start,
        std::array<int, 2> p_goal, const std::function<bool(int, int)>& p_in_town);
};

}

#endif

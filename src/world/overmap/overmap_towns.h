#ifndef SPACETRAVELLER_OVERMAP_TOWNS_H
#define SPACETRAVELLER_OVERMAP_TOWNS_H

#include "world/overmap/overmap_noise.h"

#include <array>
#include <cstdint>
#include <unordered_map>
#include <vector>

// Cities, towns, villages and camps: their outline, gates and streets. A plan comes from the world
// alone, so roads from any region are led to the same gates; the layout is drawn into a
// settlement's own grid, which already holds the water and roads.
namespace overmap {

class Grid;
class Ground;
class Hydrology;
struct Road;
struct Site;

// A wobbly circle: base x the product of a few sine harmonics.
struct Radial {
    double base = 1;
    std::vector<std::array<double, 3>> harmonics;

    Radial() = default;
    Radial(uint32_t p_seed, double p_base, uint32_t p_salt, int p_count, double p_amp);
    double operator()(double p_angle) const;
};

enum class CampStyle : uint8_t {
    NONE,
    FORT,    // bandits on open ground
    CASTLE,  // bandits in a ruin
    HIDEOUT, // bandits in the woods
    NORTH,   // clans of the cold
    DRY,     // steppe and desert tribes
    JUNGLE,  // jungle tribes
};

// Where a main street meets the edge, or the old town's wall.
struct TownEnd {
    double a;
    int x, y;  // world chunks
    bool road; // a road of the world arrives here
};

struct TownPlan {
    const Site* site = nullptr;
    uint32_t seed = 0;
    Sequence rnd{0};
    bool village = false, inner = false, walled = false;
    CampStyle style = CampStyle::NONE;
    int centre = 0, rings = 0;
    double outer_r = 0;
    std::vector<TownEnd> ends, gates;
    Radial wobble, wall_wobble;
    std::vector<double> shore;

    double outer_radius(double a) const;
    double wall_radius(double a) const;
    // Chunks from the edge, < 0 inside.
    double outside(double x, double y) const;
};

class Towns {
public:
    Towns(uint32_t p_seed, Ground& p_ground, const Hydrology& p_hydrology, const std::vector<Road>& p_roads);

    TownPlan& plan(const Site& p_site);

private:
    uint32_t seed;
    Ground& ground;
    const Hydrology& hydrology;
    const std::vector<Road>& roads;
    std::unordered_map<const Site*, TownPlan> plans;

    void plan_town(TownPlan& r_plan);
    void plan_camp(TownPlan& r_plan);
    // Chunks from the site to the first water that stops(water) along each of 72 rays, less a gap.
    template <typename Stops>
    std::vector<double> shore_limit(const Site& p_site, Stops stops);
};

// (ox, oy) is the grid's corner in world chunks.
void layout_town(Grid& r_grid, TownPlan& r_plan, int p_ox, int p_oy);
void assign_lots(Grid& r_grid, uint32_t p_seed, const TownPlan& p_plan, int p_ox, int p_oy);
void layout_village(Grid& r_grid, TownPlan& r_plan, int p_ox, int p_oy);

}

#endif

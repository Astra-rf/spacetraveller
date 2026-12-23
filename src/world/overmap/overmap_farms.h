#ifndef SPACETRAVELLER_OVERMAP_FARMS_H
#define SPACETRAVELLER_OVERMAP_FARMS_H

#include <cstdint>
#include <vector>

// Farmland around a settlement: country lanes out along its roads, a patchwork of hedged fields
// that is thick near the edge and reaches out along the lanes, and hamlets beside the lanes.
namespace overmap {

class Grid;
class Ground;
struct Site;
struct TownPlan;

// How far farmland can reach beyond a settlement's edge, in chunks.
double farm_reach(const Site& p_site);
// (ox, oy) is the grid's corner in world chunks; slope is per chunk of the grid.
void layout_farmland(Grid& r_grid, Ground& r_ground, uint32_t p_seed, const TownPlan& p_plan, int p_ox, int p_oy,
    const std::vector<float>& p_slope);

}

#endif

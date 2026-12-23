#ifndef SPACETRAVELLER_OVERMAP_CAMPS_H
#define SPACETRAVELLER_OVERMAP_CAMPS_H

// Bandit strongholds and barbarian settlements, drawn into a grid of their own that already holds
// the water and roads:
//   fort     bandits on open ground: a log wall, shacks against it, an open yard
//   castle   bandits in a ruin: a crumbling stone wall with gaps, the boss in the old keep
//   hideout  bandits in the woods: clearings under the trees, a wall only across the way in
//   north    clans of the cold: an earth bank and log wall, longhouses around a great hall
//   dry      steppe and desert tribes: family rings of tents around their herds, no wall
//   jungle   jungle tribes: hut clearings along winding paths around a stone shrine
namespace overmap {

class Grid;
struct TownPlan;

// Chunks around the outline a camp may use, for pens and banks.
constexpr int CAMP_ROOM = 9;

// (ox, oy) is the grid's corner in world chunks.
void layout_camp(Grid& r_grid, const TownPlan& p_plan, int p_ox, int p_oy);

}

#endif

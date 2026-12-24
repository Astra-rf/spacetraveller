#ifndef SPACETRAVELLER_OVERMAP_CAMPS_H
#define SPACETRAVELLER_OVERMAP_CAMPS_H

#include "world/overmap/overmap_types.h"

#include <array>
#include <cstdint>

// Bandit camps and barbarian settlements. Each is a square block of chunks of one type, which a
// single structure fills, with a trail up to the middle of one side: the gate.
namespace overmap {

class Grid;
class Ground;
struct Site;

// Chunks around a site a camp may use to find dry ground.
constexpr int CAMP_ROOM = 10;

// The kind of camp at a stronghold or barbarian settlement: by culture, or for bandits by the
// ground, a hideout in the woods and a ruin now and then, mostly on hills.
Type camp_type(uint32_t p_seed, const Site& p_site, Ground& p_ground);

// Whether a block and the chunks around it lie in one region, so that region alone can build it.
bool camp_fits_region(Type p_type, int p_x, int p_y);

// The chunk before the gate of a camp whose corner is (x, y), on the side nearest a target.
std::array<int, 2> camp_front(Type p_type, int p_x, int p_y, int p_to_x, int p_to_y);

// Draws a site's camp into a grid that already holds the water and roads, on dry ground as near
// the site as possible. (ox, oy) is the grid's corner in world chunks.
void layout_camp(Grid& r_grid, Type p_type, const Site& p_site, int p_ox, int p_oy);

}

#endif

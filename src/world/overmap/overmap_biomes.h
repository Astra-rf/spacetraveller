#ifndef SPACETRAVELLER_OVERMAP_BIOMES_H
#define SPACETRAVELLER_OVERMAP_BIOMES_H

#include "world/overmap/overmap_types.h"

#include <cstdint>

// What grows on each dry land chunk, from its climate and lie.
namespace overmap {

struct BiomeSite {
    double e;        // ground height
    double slope;    // over neighbouring chunks
    double steep;    // over a few chunks each way
    double temp;     // annual mean °C
    double aridity;  // rain / potential evaporation
    double wetness;  // 0 parched .. 1 waterlogged
    double hand;     // height above the nearest river bed
};

// Altitude lines, as annual mean °C: no trees above the first, snow above the second.
constexpr double TREELINE = 2, SNOWLINE = -2;

Type biome_at(uint32_t seed, double x, double y, const BiomeSite& s);
// Above the forest threshold is forest; higher is deeper inside a patch.
double forest_density(uint32_t seed, double x, double y);
inline bool is_forest(Type t) {
    return t >= Type::FOREST && t <= Type::DRY_FOREST;
}

}

#endif

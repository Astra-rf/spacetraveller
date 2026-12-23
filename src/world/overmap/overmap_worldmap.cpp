#include "world/overmap/overmap_worldmap.h"

#include "world/overmap/overmap_hydrology.h"
#include "world/overmap/overmap_rivers.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace overmap {

namespace {

using Colour = std::array<double, 3>;

Colour ocean_colour(double e) {
    if (e < -0.35) return {25, 57, 83};
    if (e < -0.18) return {34, 79, 105};
    if (e < -0.07) return {48, 103, 124};
    return {69, 128, 137};
}

const Colour LAKE = {79, 143, 176};
const Colour RIVER_COLOUR = {40, 100, 200};
const Colour NO_BIOME = {40, 60, 80};

}

WorldMap paint_world_map(const Hydrology& hy, const Rivers& rivers, const std::vector<Type>& cell_biomes,
        const std::vector<std::array<uint8_t, 3>>& type_colours) {
    const int w = hy.w, h = hy.h, n = w * h;
    const std::vector<uint8_t>& is_river = rivers.river_cells();

    // Strahler order of the river network; reverse flood order visits every cell before its parent.
    std::vector<uint8_t> strahler(n, 0), best(n, 0), ties(n, 0);
    for (int k = hy.count - 1; k >= 0; k--) {
        const int i = hy.order[k];
        if (!is_river[i]) continue;
        strahler[i] = best[i] == 0 ? 1 : best[i] + (ties[i] >= 2 ? 1 : 0);
        const int p = hy.parent[i];
        if (p < 0 || hy.sea[p]) continue;
        if (strahler[i] > best[p]) {
            best[p] = strahler[i];
            ties[p] = 1;
        } else if (strahler[i] == best[p]) {
            ties[p]++;
        }
    }

    WorldMap map{hy.x0, hy.y0, Hydrology::CELL, w, h, std::vector<uint8_t>(static_cast<size_t>(n) * 3)};
    auto land_elev = [&](int j, int i) { return j >= 0 && j < n && hy.in_zone[j] && !hy.sea[j] ? hy.elev[j] : hy.elev[i]; };
    for (int i = 0; i < n; i++) {
        Colour c;
        if (hy.sea[i]) {
            c = ocean_colour(hy.elev[i]);
        } else if (hy.lake_id[i] >= 0) {
            c = LAKE;
        } else {
            if (cell_biomes[i] == Type::NONE) {
                c = NO_BIOME;
            } else {
                const std::array<uint8_t, 3>& biome = type_colours[static_cast<int>(cell_biomes[i])];
                c = {static_cast<double>(biome[0]), static_cast<double>(biome[1]), static_cast<double>(biome[2])};
            }
            const double slope = (land_elev(i - 1, i) - land_elev(i + 1, i)) + (land_elev(i - w, i) - land_elev(i + w, i));
            const double shade = std::clamp(1 + slope * 3, 0.55, 1.3);
            for (double& v : c) v *= shade;
            if (is_river[i]) {
                const double t = std::min(1.0, 0.45 + 0.12 * strahler[i]);
                for (int k = 0; k < 3; k++) c[k] += (RIVER_COLOUR[k] - c[k]) * t;
            }
        }
        for (int k = 0; k < 3; k++) map.rgb[i * 3 + k] = static_cast<uint8_t>(std::clamp(std::round(c[k]), 0.0, 255.0));
    }
    return map;
}

}

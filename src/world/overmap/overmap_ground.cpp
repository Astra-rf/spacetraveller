#include "world/overmap/overmap_ground.h"

#include "world/overmap/overmap_climate.h"
#include "world/overmap/overmap_hydrology.h"
#include "world/overmap/overmap_noise.h"
#include "world/overmap/overmap_terrain.h"

#include <algorithm>
#include <cmath>

namespace overmap {

namespace {

constexpr int LATTICE = 3;
constexpr double SHORE_BAND = 0.012;
constexpr int SITE_PAD = 3;

}

Ground::Ground(const Terrain& p_terrain, const PlateClimate& p_climate, const Hydrology& p_hydrology, const Rivers& p_rivers) :
        terrain(p_terrain),
        climate(p_climate),
        hydrology(p_hydrology),
        rivers(p_rivers),
        sampler(p_rivers) {
}

double Ground::raw_height(double x, double y) const {
    return terrain.elevation_at(x, y) + hydrology.erosion_at(x, y);
}

RiverSample Ground::sample(int x, int y) {
    return sampler.sample(x, y, raw_height(x, y));
}

bool Ground::under_water(int x, int y, double e) const {
    return hydrology.water_at(x, y, e) != Water::NONE;
}

double Ground::lake_level(int x, int y) const {
    return hydrology.lake_level(x, y);
}

Ground::Point Ground::point(int x, int y) {
    const RiverSample s = sample(x, y);
    return {static_cast<float>(s.e), static_cast<float>(std::max(s.flood, s.delta))};
}

RoadWater Ground::river_water_at(int x, int y) {
    const int rx = static_cast<int>(std::floor(x / static_cast<double>(REGION)));
    const int ry = static_cast<int>(std::floor(y / static_cast<double>(REGION)));
    auto [it, added] = river_water.try_emplace(pack_xy(rx, ry));
    std::vector<RoadWater>& codes = it->second;
    if (added) {
        RiverCells cells(REGION);
        rivers.mark(rx * REGION, ry * REGION, REGION, cells);
        codes.assign(REGION * REGION, RoadWater::NONE);
        for (int i = 0; i < REGION * REGION; i++) {
            if (cells.width[i] > 0) {
                codes[i] = cells.feature[i] == FEATURE_WATERFALL ? RoadWater::WATERFALL
                    : cells.feature[i] == FEATURE_FORD          ? RoadWater::FORD
                    : cells.width[i] >= RIVER::river_width      ? RoadWater::WIDE
                                                                : RoadWater::BROOK;
            } else if (cells.oxbow[i]) {
                codes[i] = RoadWater::OXBOW;
            }
        }
    }
    return codes[(y - ry * REGION) * REGION + x - rx * REGION];
}

RoadGround Ground::road(int x, int y, bool p_exact) {
    double e = 0, wet = 0;
    if (p_exact) {
        const Point p = point(x, y);
        e = p.e;
        wet = p.wet;
    } else {
        const int i = static_cast<int>(std::floor(x / static_cast<double>(LATTICE)));
        const int j = static_cast<int>(std::floor(y / static_cast<double>(LATTICE)));
        const double u = static_cast<double>(x) / LATTICE - i, v = static_cast<double>(y) / LATTICE - j;
        for (int b = 0; b <= (v ? 1 : 0); b++) {
            for (int a = 0; a <= (u ? 1 : 0); a++) {
                const double w = (a ? u : 1 - u) * (b ? v : 1 - v);
                auto [it, added] = lattice.try_emplace(pack_xy(i + a, j + b));
                if (added) it->second = point((i + a) * LATTICE, (j + b) * LATTICE);
                e += w * it->second.e;
                wet += w * it->second.wet;
            }
        }
        // The shoreline has to be right.
        if (e - std::max(0.0, lake_level(x, y)) < SHORE_BAND) {
            const Point p = point(x, y);
            e = p.e;
            wet = p.wet;
        }
    }
    return {e, under_water(x, y, e) ? RoadWater::SEA : river_water_at(x, y), wet};
}

BiomeSite Ground::site(int x, int y) {
    const RiverSample s = sample(x, y);
    const double e = s.e, hand = std::min(s.hand, 1.0);
    auto g = [&](int dx, int dy) { return height(x + dx, y + dy); };
    const double slope = std::max(std::abs(g(1, 0) - g(-1, 0)), std::abs(g(0, 1) - g(0, -1))) * 0.5;
    const double north = g(0, -SITE_PAD), south = g(0, SITE_PAD);
    const double steep = std::max(std::abs(g(SITE_PAD, 0) - g(-SITE_PAD, 0)), std::abs(south - north)) / (2 * SITE_PAD);
    const double south_fall = (north - south) / (2 * SITE_PAD) * METERS_PER_UNIT / 24;
    const double temp = climate.temperature_at(x, y, e, south_fall);
    const double aridity = hydrology.rainfall_at(x, y) / potential_evaporation(temp);
    const double wetness = ground_wetness(aridity, hydrology.flow_km2(x, y), slope, hand);
    return {e, slope, steep, temp, aridity, wetness, hand};
}

}

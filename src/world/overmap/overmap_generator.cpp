#include "world/overmap/overmap_generator.h"

#include "world/overmap/overmap_biomes.h"
#include "world/overmap/overmap_grid.h"
#include "world/overmap/overmap_noise.h"
#include "world/overmap/overmap_wetlands.h"

#include <limits>

namespace overmap {

namespace {

constexpr int PAD = 3;
constexpr float TROPIC = 20; // °C above which salt marshes grow mangroves

// What the river sampler says about a chunk besides its ground.
struct Riverside {
    float hand, flood, delta, mouth;
};

namespace BEACH {
constexpr double width = 1.8, vary = 0.75, scale = 70, rough = 0.35, max_slope = 0.004;
}

// Beach width in chunks along this stretch of coast; steep shores have none.
double beach_width(uint32_t seed, double x, double y, double slope) {
    if (slope > BEACH::max_slope) return 0;
    return BEACH::width + BEACH::vary * fbm(seed, x, y, BEACH::scale, 2, 140) / 0.286 +
        BEACH::rough * simplex2(seed, x / 6, y / 6, 142) - slope / BEACH::max_slope;
}

// Whether the wild land shows through what is drawn over it: rivers, paths, farmland, buildings.
bool keeps_land(Type p_type) {
    switch (p_type) {
        case Type::ROAD:
        case Type::ALLEY:
        case Type::WALL:
        case Type::GATE:
        case Type::PLAZA:
        case Type::PARK: return false; // Cover the whole chunk themselves
        default: return (p_type >= Type::RIVER && p_type <= Type::OXBOW_LAKE) || p_type > Type::SNOWFIELD;
    }
}

Type river_type(uint8_t p_feature, float p_width) {
    switch (p_feature) {
        case FEATURE_WATERFALL: return Type::WATERFALL;
        case FEATURE_FORD: return Type::FORD;
        case FEATURE_RAPIDS: return Type::RAPIDS;
        case FEATURE_SPRING: return Type::SPRING;
        case FEATURE_ESTUARY: return Type::ESTUARY;
        default: return p_width >= RIVER::river_width ? Type::RIVER : Type::STREAM;
    }
}

}

OvermapGenerator::OvermapGenerator(uint32_t p_seed) :
        terrain(p_seed),
        climate(terrain),
        hydrology(terrain, climate),
        rivers(terrain, hydrology),
        ground(terrain, climate, hydrology, rivers),
        cell_biomes(hydrology.cell_biomes(p_seed)),
        settlements(p_seed, hydrology, rivers, ground, cell_biomes),
        roads(p_seed, hydrology, rivers, ground, settlements.sites(), cell_biomes),
        towns(p_seed, ground, roads.roads()),
        places(p_seed, ground, settlements.sites(), roads, towns),
        wild(p_seed, ground, settlements.sites(), roads, towns) {
}

std::vector<Type> OvermapGenerator::generate_region(int p_region_x, int p_region_y, std::vector<Type>* r_land) {
    const uint32_t seed = terrain.seed();
    const int n = REGION + PAD * 2, ox = p_region_x * REGION, oy = p_region_y * REGION;
    // River-carved ground with a border, so slopes and coasts read right at the region's edges.
    std::vector<float> padded(static_cast<size_t>(n) * n);
    std::vector<Riverside> riverside(REGION * REGION);
    Rivers::Sampler sampler(rivers);
    for (int py = -PAD; py < REGION + PAD; py++) {
        for (int px = -PAD; px < REGION + PAD; px++) {
            const RiverSample s = sampler.sample(ox + px, oy + py, ground.raw_height(ox + px, oy + py));
            padded[(py + PAD) * n + px + PAD] = static_cast<float>(s.e);
            if (px < 0 || py < 0 || px >= REGION || py >= REGION) continue;
            riverside[py * REGION + px] = {static_cast<float>(std::min(s.hand, 1.0)), static_cast<float>(s.flood),
                static_cast<float>(s.delta), static_cast<float>(s.mouth)};
        }
    }
    auto ground = [&](int p) { return static_cast<double>(padded[p]); };
    RiverCells cells(REGION);
    rivers.mark(ox, oy, REGION, cells);

    // Water first, then roads and settlements, then the land's own ground wherever nothing was built.
    Grid grid(REGION);
    std::vector<Type> land(REGION * REGION, Type::NONE);
    for (int y = 0; y < REGION; y++) {
        for (int x = 0; x < REGION; x++) {
            const int i = y * REGION + x, p = (y + PAD) * n + x + PAD;
            const double wx = ox + x, wy = oy + y, e = ground(p);
            const Riverside& side = riverside[i];
            Type& type = grid.c[i];

            const float slope = static_cast<float>(
                std::max(std::abs(ground(p + 1) - ground(p - 1)), std::abs(ground(p + n) - ground(p - n))) * 0.5);
            int near = std::numeric_limits<int>::max();
            for (int dy = -PAD; dy <= PAD; dy++) {
                for (int dx = -PAD; dx <= PAD; dx++) {
                    if (padded[p + dy * n + dx] <= 0) near = std::min(near, dx * dx + dy * dy);
                }
            }
            const bool coastal = near != std::numeric_limits<int>::max();
            auto temperature = [&] {
                const double south_fall = (ground(p - PAD * n) - ground(p + PAD * n)) / (2 * PAD) * METERS_PER_UNIT / 24;
                return static_cast<float>(climate.temperature_at(wx, wy, e, south_fall));
            };

            // Sea and lakes cover rivers.
            const Water water = hydrology.water_at(wx, wy, e);
            const bool river = water == Water::NONE && cells.width[i] > 0;
            const bool oxbow = water == Water::NONE && !river && cells.oxbow[i];
            Wetland wetland = Wetland::NONE;
            if ((water == Water::NONE && !river && !oxbow) || water == Water::SEA) {
                wetland = wetland_at(seed, wx, wy,
                    {e, slope, coastal, side.hand, side.flood, side.delta, side.mouth, hydrology.lake_level(wx, wy)});
            }

            auto wild_land = [&] {
                if (e <= 0) return Type::PLAINS;
                const double steep = std::max(std::abs(ground(p + PAD) - ground(p - PAD)),
                    std::abs(ground(p + PAD * n) - ground(p - PAD * n))) / (2 * PAD);
                const float flow = static_cast<float>(hydrology.flow_km2(wx, wy));
                const float temp = temperature();
                const float rainfall = static_cast<float>(hydrology.rainfall_at(wx, wy));
                const float aridity = static_cast<float>(rainfall / potential_evaporation(temp));
                const float wetness = static_cast<float>(ground_wetness(aridity, flow, slope, side.hand));
                return biome_at(seed, wx, wy, {e, slope, steep, temp, aridity, wetness, side.hand});
            };

            if (river) {
                type = river_type(cells.feature[i], cells.width[i]);
            } else if (wetland == Wetland::MUDFLAT) {
                type = Type::MUDFLAT;
            } else if (water == Water::SEA) {
                type = Type::OCEAN;
            } else if (water == Water::LAKE) {
                type = Type::LAKE;
            } else if (oxbow) {
                type = Type::OXBOW_LAKE;
            } else if (wetland == Wetland::SALT_MARSH) {
                type = temperature() > TROPIC ? Type::MANGROVE : Type::SALT_MARSH;
            } else if (wetland == Wetland::MARSH) {
                type = Type::MARSH;
            } else if (coastal && static_cast<float>(std::sqrt(static_cast<double>(near))) <= PAD &&
                    static_cast<float>(std::sqrt(static_cast<double>(near))) <= beach_width(seed, wx, wy, slope)) {
                type = Type::BEACH;
            }

            if (type == Type::BEACH) {
                land[i] = Type::BEACH;
            } else if (type == Type::NONE || (r_land && type != Type::OCEAN && type != Type::LAKE)) {
                land[i] = wild_land();
            }
        }
    }
    roads.draw(grid, ox, oy, towns);
    places.place(grid, ox, oy);
    wild.place_road_camps(grid, ox, oy);
    wild.place_entrances(grid, ox, oy);
    for (int i = 0; i < REGION * REGION; i++) {
        if (grid.c[i] == Type::NONE) grid.c[i] = land[i];
        if (!keeps_land(grid.c[i])) land[i] = Type::NONE;
    }
    if (r_land) *r_land = std::move(land);
    return std::move(grid.c);
}

}

#include "world_generator.h"
#include "data/structure_db.h"
#include "core/id_registry.h"
#include "data/chunk_db.h"
#include "data/dungeon_db.h"
#include "data/feature_db.h"
#include "data/tile_db.h"
#include "data/tile_group_db.h"
#include "core/tag_registry.h"
#include "cave_generator.h"
#include "dungeon_generator.h"
#include "mine_generator.h"
#include "ore_generator.h"
#include "sewer_generator.h"
#include "world/overmap/overmap_noise.h"
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/variant/utility_functions.hpp>
#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>
#include <unordered_set>

using namespace godot;

namespace {

constexpr double PATCH_SCALE = 11, PATCH_FINE = 3, PATCH_ROUGH = 0.2;
constexpr int PATCH_SALT = 170;

double patch_noise(uint32_t p_seed, double p_x, double p_y, int p_salt) {
    return overmap::simplex2(p_seed, p_x / PATCH_SCALE, p_y / PATCH_SCALE, p_salt) +
        PATCH_ROUGH * overmap::simplex2(p_seed, p_x / PATCH_FINE, p_y / PATCH_FINE, p_salt + 1);
}

// The patch noise level that leaves p_share of all tiles above it, read off a sorted sample.
double patch_level(double p_share) {
    static const std::vector<double> sorted = [] {
        std::vector<double> v(16384);
        for (size_t i = 0; i < v.size(); i++) v[i] = patch_noise(1, i * 7.31, i * 3.17 + (i % 97) * 11.3, PATCH_SALT);
        std::sort(v.begin(), v.end());
        return v;
    }();
    const double at = std::clamp(1 - p_share, 0.0, 1.0) * static_cast<double>(sorted.size() - 1);
    return sorted[static_cast<size_t>(at)];
}

constexpr int BLUR_REACH = 2, BLUR_SIDE = BLUR_REACH * 2 + 1;

// How hard each chunk around pulls on a spot in the middle one, row by row, fading smoothly with
// distance. The spot is measured in chunks from the middle chunk's corner.
std::array<double, BLUR_CHUNKS> chunk_pulls(double p_u, double p_v) {
    static constexpr double RADIUS = 1.6;
    std::array<double, BLUR_CHUNKS> pulls{};
    for (int i = 0; i < BLUR_CHUNKS; i++) {
        const double ex = i % BLUR_SIDE - BLUR_REACH + 0.5 - p_u, ey = i / BLUR_SIDE - BLUR_REACH + 0.5 - p_v;
        const double k = std::max(0.0, 1 - (ex * ex + ey * ey) / (RADIUS * RADIUS));
        pulls[i] = k * k;
    }
    return pulls;
}

// The side that pulls hardest on a spot, the runner-up, and how far ahead the first is: 0 even, 1 alone.
struct SidePull {
    int side = -1;
    int next = -1;
    double lead = 1;
};

// p_side_of names the side of each chunk around, -1 for none.
SidePull side_pull(const int8_t (&p_side_of)[BLUR_CHUNKS], double p_tile_x, double p_tile_y) {
    const int T = WorldCoords::CHUNK_SIZE;
    const auto pulls = chunk_pulls((p_tile_x + 0.5) / T, (p_tile_y + 0.5) / T);
    double weight[BLUR_CHUNKS] = {};
    for (int i = 0; i < BLUR_CHUNKS; i++) {
        if (p_side_of[i] >= 0) weight[p_side_of[i]] += pulls[i];
    }
    SidePull result;
    double first = 0, second = 0;
    for (int i = 0; i < BLUR_CHUNKS; i++) {
        if (weight[i] > first) {
            second = first;
            result.next = result.side;
            first = weight[i];
            result.side = i;
        } else if (weight[i] > second) {
            second = weight[i];
            result.next = i;
        }
    }
    if (first > 0) result.lead = (first - second) / (first + second);
    return result;
}

}

WorldGenerator::WorldGenerator() :
    ore_generator(std::make_unique<OreGenerator>()),
    sewer_generator(std::make_unique<SewerGenerator>()) {}
WorldGenerator::~WorldGenerator() = default;

static uint64_t dungeon_dynamic_cell_key(int p_x, int p_y) {
    return WorldCoords::pack_coords(p_x, p_y);
}

static Vector2i resolve_surface_feature_source_pos(
    int p_local_x,
    int p_local_y,
    const Vector2i& p_source_size,
    uint8_t p_rotation
) {
    switch (p_rotation) {
        case WorldCoords::ROT_WEST:
            return Vector2i(p_local_y, p_source_size.y - 1 - p_local_x);
        case WorldCoords::ROT_EAST:
            return Vector2i(p_source_size.x - 1 - p_local_y, p_local_x);
        case WorldCoords::ROT_NORTH:
            return Vector2i(p_source_size.x - 1 - p_local_x, p_source_size.y - 1 - p_local_y);
        case WorldCoords::ROT_SOUTH:
        default:
            return Vector2i(p_local_x, p_local_y);
    }
}

static Vector2i resolve_surface_feature_placed_pos(
    int p_source_x,
    int p_source_y,
    const Vector2i& p_source_size,
    uint8_t p_rotation
) {
    switch (p_rotation) {
        case WorldCoords::ROT_WEST:
            return Vector2i(p_source_size.y - 1 - p_source_y, p_source_x);
        case WorldCoords::ROT_EAST:
            return Vector2i(p_source_y, p_source_size.x - 1 - p_source_x);
        case WorldCoords::ROT_NORTH:
            return Vector2i(p_source_size.x - 1 - p_source_x, p_source_size.y - 1 - p_source_y);
        case WorldCoords::ROT_SOUTH:
        default:
            return Vector2i(p_source_x, p_source_y);
    }
}

static bool surface_feature_rotation_swaps_size(uint8_t p_rotation) {
    return p_rotation == WorldCoords::ROT_EAST || p_rotation == WorldCoords::ROT_WEST;
}

static uint8_t compose_surface_feature_rotation(uint8_t p_local_rotation, uint8_t p_chunk_rotation) {
    return static_cast<uint8_t>((p_local_rotation + p_chunk_rotation) & WorldCoords::ROTATION_MASK);
}

static Vector2i get_rotated_surface_feature_size(const Vector2i& p_size, uint8_t p_rotation) {
    return surface_feature_rotation_swaps_size(p_rotation) ? Vector2i(p_size.y, p_size.x) : p_size;
}

static Vector2i rotate_chunk_local_pos(const Vector2i& p_pos, const Vector2i& p_size, uint8_t p_rotation) {
    const int max_coord = WorldCoords::CHUNK_SIZE - 1;
    switch (p_rotation) {
        case WorldCoords::ROT_WEST:
            return Vector2i(max_coord - p_pos.y - p_size.y + 1, p_pos.x);
        case WorldCoords::ROT_NORTH:
            return Vector2i(max_coord - p_pos.x - p_size.x + 1, max_coord - p_pos.y - p_size.y + 1);
        case WorldCoords::ROT_EAST:
            return Vector2i(p_pos.y, max_coord - p_pos.x - p_size.x + 1);
        case WorldCoords::ROT_SOUTH:
        default:
            return p_pos;
    }
}

static Vector2i rotate_layout_pos(
    const Vector2i& p_pos,
    const Vector2i& p_size,
    const Vector2i& p_layout_size,
    uint8_t p_rotation
) {
    switch (p_rotation) {
        case WorldCoords::ROT_WEST:
            return Vector2i(p_layout_size.y - p_pos.y - p_size.y, p_pos.x);
        case WorldCoords::ROT_NORTH:
            return Vector2i(
                p_layout_size.x - p_pos.x - p_size.x,
                p_layout_size.y - p_pos.y - p_size.y
            );
        case WorldCoords::ROT_EAST:
            return Vector2i(p_pos.y, p_layout_size.x - p_pos.x - p_size.x);
        case WorldCoords::ROT_SOUTH:
        default:
            return p_pos;
    }
}

static uint8_t get_center_facing_rotation(
    const Vector2i& p_area_origin,
    const Vector2i& p_area_size,
    const Vector2i& p_layout_size
) {
    const float layout_center_x = (static_cast<float>(p_layout_size.x) - 1.0f) * 0.5f;
    const float layout_center_y = (static_cast<float>(p_layout_size.y) - 1.0f) * 0.5f;
    const float area_center_x = static_cast<float>(p_area_origin.x) + (static_cast<float>(p_area_size.x) - 1.0f) * 0.5f;
    const float area_center_y = static_cast<float>(p_area_origin.y) + (static_cast<float>(p_area_size.y) - 1.0f) * 0.5f;
    const float dx = layout_center_x - area_center_x;
    const float dy = layout_center_y - area_center_y;

    if (std::abs(dx) > std::abs(dy)) {
        return dx >= 0.0f ? WorldCoords::ROT_EAST : WorldCoords::ROT_WEST;
    }
    return dy >= 0.0f ? WorldCoords::ROT_SOUTH : WorldCoords::ROT_NORTH;
}

static uint8_t parse_feature_facing(const String& p_facing, uint8_t p_default) {
    const String facing = p_facing.strip_edges().to_lower();
    if (facing == "south" || facing == "s") return WorldCoords::ROT_SOUTH;
    if (facing == "west" || facing == "w") return WorldCoords::ROT_WEST;
    if (facing == "north" || facing == "n") return WorldCoords::ROT_NORTH;
    if (facing == "east" || facing == "e") return WorldCoords::ROT_EAST;
    return p_default;
}

uint32_t WorldGenerator::get_default_biome_chunk_data(int p_z) const {
    uint16_t biome_id = id_void;
    if (p_z == -1) {
        biome_id = id_underground_earth;
    } else if (p_z < -1) {
        biome_id = id_solid_rock;
    }
    return biome_id;
}

BiomeLayer& WorldGenerator::get_or_create_biome_layer(int p_z) {
    auto it = biome_layers.find(p_z);
    if (it != biome_layers.end()) return it->second;

    BiomeLayer layer;
    layer.z = p_z;
    layer.default_chunk_data = get_default_biome_chunk_data(p_z);
    auto inserted = biome_layers.emplace(p_z, std::move(layer));
    return inserted.first->second;
}

const BiomeLayer* WorldGenerator::get_biome_layer(int p_z) const {
    auto it = biome_layers.find(p_z);
    return it != biome_layers.end() ? &it->second : nullptr;
}

void WorldGenerator::set_world_seed(int p_world_seed) {
    world_seed = p_world_seed;
    overmap_generator.reset();
    invalidate_cache();
}

const Region& WorldGenerator::get_region(const Vector2i& p_region_pos) {
    const uint64_t key = WorldCoords::pack_coords(p_region_pos.x, p_region_pos.y);
    if (last_region && last_region_key == key) return *last_region;

    auto it = regions.find(key);
    if (it == regions.end()) {
        setup_biome_rules();
        Region region;
        generate_region(p_region_pos, region);
        it = regions.emplace(key, std::move(region)).first;
        add_region_sewers(p_region_pos, it->second);
        dungeon_entrance_cache_valid = false;
    }
    last_region_key = key;
    last_region = &it->second;
    return it->second;
}

uint32_t WorldGenerator::get_surface_chunk_data(int p_chunk_x, int p_chunk_y) {
    const Vector2i region_pos = WorldCoords::region_of_chunk(p_chunk_x, p_chunk_y);
    const Region& region = get_region(region_pos);
    const int local_x = p_chunk_x - region_pos.x * WorldCoords::REGION_SIZE;
    const int local_y = p_chunk_y - region_pos.y * WorldCoords::REGION_SIZE;
    return region.chunks[local_y * WorldCoords::REGION_SIZE + local_x];
}

uint16_t WorldGenerator::get_surface_land_id(int p_chunk_x, int p_chunk_y) {
    const Vector2i region_pos = WorldCoords::region_of_chunk(p_chunk_x, p_chunk_y);
    const Region& region = get_region(region_pos);
    const int local_x = p_chunk_x - region_pos.x * WorldCoords::REGION_SIZE;
    const int local_y = p_chunk_y - region_pos.y * WorldCoords::REGION_SIZE;
    return region.land[local_y * WorldCoords::REGION_SIZE + local_x];
}

namespace {

constexpr uint8_t SHORE_LAND = overmap::CHANNEL_STONE + 1;
constexpr uint8_t WET_PLANT = SHORE_LAND + 1;

}

bool WorldGenerator::chunk_has(uint16_t p_chunk_id, uint16_t p_tag) const {
    const ChunkDb* chunk_db = ChunkDb::get_singleton();
    return p_tag != 0 && chunk_db && chunk_db->has_tag(p_chunk_id, p_tag);
}

const ChunkWater* WorldGenerator::get_water(int p_chunk_x, int p_chunk_y, uint16_t p_chunk_id) {
    static constexpr size_t WATER_KEPT = 4096;
    // Wild land, water, rural roads and fields take rivers and shores; towns, camps and buildings keep their ground.
    if (!chunk_has(p_chunk_id, tag_open_ground)) return nullptr;

    const uint64_t key = WorldCoords::pack_coords(p_chunk_x, p_chunk_y);
    auto it = water_cache.find(key);
    if (it == water_cache.end()) {
        if (water_cache.size() >= WATER_KEPT) water_cache.clear();
        it = water_cache.try_emplace(key).first;
        overmap().carve_channels(p_chunk_x, p_chunk_y, it->second.tiles);
        add_shore(p_chunk_x, p_chunk_y, chunk_has(p_chunk_id, tag_still_water), it->second);
        if (chunk_has(p_chunk_id, tag_wetland)) add_pools(p_chunk_x, p_chunk_y, p_chunk_id, it->second);
    }
    return it->second.tiles.empty() ? nullptr : &it->second;
}

// Every chunk around counts as water or land at its middle; a smooth blur of those, roughened
// with noise, puts each tile in the sea, its shallows or on land. Built-up chunks side with the
// chunk being drawn, so water runs right up to a town and never cuts into it.
void WorldGenerator::add_shore(int p_chunk_x, int p_chunk_y, bool p_wet, ChunkWater& r_water) {
    static constexpr double COARSE = 0.12, COARSE_SCALE = 12, FINE = 0.05, FINE_SCALE = 4, DEEP = 0.64;
    const int T = WorldCoords::CHUNK_SIZE;
    bool wet[BLUR_CHUNKS];
    bool mixed = false;
    for (int i = 0; i < BLUR_CHUNKS; i++) {
        const int nx = p_chunk_x + i % BLUR_SIDE - BLUR_REACH, ny = p_chunk_y + i / BLUR_SIDE - BLUR_REACH;
        const uint16_t id = static_cast<uint16_t>(get_surface_chunk_data(nx, ny) & WorldCoords::ID_MASK);
        wet[i] = chunk_has(id, tag_open_ground) ? chunk_has(id, tag_still_water) : p_wet;
        mixed |= wet[i] != p_wet;
    }
    if (!mixed) {
        if (p_wet) r_water.tiles.assign(T * T, overmap::CHANNEL_DEEP);
        return;
    }
    if (r_water.tiles.empty()) r_water.tiles.assign(T * T, overmap::CHANNEL_NONE);

    const uint32_t seed = static_cast<uint32_t>(world_seed);
    bool any = false;
    for (int ty = 0; ty < T; ty++) {
        for (int tx = 0; tx < T; tx++) {
            const auto pulls = chunk_pulls((tx + 0.5) / T, (ty + 0.5) / T);
            double sum = 0, weight = 0;
            for (int i = 0; i < BLUR_CHUNKS; i++) {
                if (wet[i]) sum += pulls[i];
                weight += pulls[i];
            }
            const double wx = static_cast<double>(p_chunk_x) * T + tx, wy = static_cast<double>(p_chunk_y) * T + ty;
            const double field = sum / weight + COARSE * overmap::simplex2(seed, wx / COARSE_SCALE, wy / COARSE_SCALE, 163) +
                FINE * overmap::simplex2(seed, wx / FINE_SCALE, wy / FINE_SCALE, 164);
            uint8_t& tile = r_water.tiles[ty * T + tx];
            if (field > 0.5) {
                const uint8_t sea = field > DEEP ? overmap::CHANNEL_DEEP : overmap::CHANNEL_SHALLOW;
                tile = tile >= overmap::CHANNEL_SHALLOW ? std::max(tile, sea) : sea;
            } else if (p_wet && tile == overmap::CHANNEL_NONE) {
                tile = SHORE_LAND;
            }
            any |= tile != overmap::CHANNEL_NONE;
        }
    }
    if (!any) r_water.tiles.clear();
}

// Wetland water from smooth noise: reed-fringed ponds in a marsh, winding creeks across a salt
// marsh, mangroves standing in shallows, a few puddles on a mudflat. Pools shrink away from any
// side that borders dry land, so they never end in a straight chunk edge.
void WorldGenerator::add_pools(int p_chunk_x, int p_chunk_y, uint16_t p_chunk_id, ChunkWater& r_water) {
    static constexpr double FADE = 6, FADE_RISE = 0.8, FRINGE = 0.1;
    static constexpr double CREEK_SCALE = 18, CREEK_WIDTH = 0.07, CREEK_POOLS = 0.6;
    static constexpr double REEDS = 0.5, MANGROVES = 0.25;
    const int T = WorldCoords::CHUNK_SIZE;
    const bool marsh = p_chunk_id == chunk_of(overmap::Type::MARSH);
    const bool mangrove = p_chunk_id == chunk_of(overmap::Type::MANGROVE);
    const bool creeks = p_chunk_id == chunk_of(overmap::Type::SALT_MARSH);
    double scale = 11, level = 0.38;
    if (mangrove) {
        scale = 8;
        level = -0.15;
    } else if (p_chunk_id == chunk_of(overmap::Type::MUDFLAT)) {
        scale = 9;
        level = 0.5;
    } else if (creeks) {
        scale = 5;
        level = CREEK_POOLS;
    }
    r_water.plant = mangrove ? id_mangrove : id_reeds;

    static const int SIDES[4][2] = {{0, -1}, {1, 0}, {0, 1}, {-1, 0}};
    bool dry_side[4];
    for (int i = 0; i < 4; i++) {
        const uint16_t id = static_cast<uint16_t>(get_surface_chunk_data(p_chunk_x + SIDES[i][0], p_chunk_y + SIDES[i][1]) & WorldCoords::ID_MASK);
        dry_side[i] = !chunk_has(id, tag_wetland) && !chunk_has(id, tag_water);
    }
    if (r_water.tiles.empty()) r_water.tiles.assign(T * T, overmap::CHANNEL_NONE);

    const uint32_t seed = static_cast<uint32_t>(world_seed);
    bool any = false;
    for (int ty = 0; ty < T; ty++) {
        for (int tx = 0; tx < T; tx++) {
            uint8_t& tile = r_water.tiles[ty * T + tx];
            if (tile >= overmap::CHANNEL_SHALLOW) {
                any = true;
                continue;
            }
            const double edge[4] = {ty + 0.5, T - tx - 0.5, T - ty - 0.5, tx + 0.5};
            double rise = 0;
            for (int i = 0; i < 4; i++) {
                if (dry_side[i]) rise = std::max(rise, FADE_RISE * std::max(0.0, 1 - edge[i] / FADE));
            }
            const double wx = static_cast<double>(p_chunk_x) * T + tx, wy = static_cast<double>(p_chunk_y) * T + ty;
            double margin = overmap::simplex2(seed, wx / scale, wy / scale, 165) - level - rise;
            if (creeks) {
                margin = std::max(margin, CREEK_WIDTH * (1 - rise / FADE_RISE) -
                    std::abs(overmap::simplex2(seed, wx / CREEK_SCALE, wy / CREEK_SCALE, 166)));
            }
            if (margin > 0) {
                const double roll = overmap::unit(seed, static_cast<int64_t>(wx), static_cast<int64_t>(wy), 167);
                const bool plant = mangrove ? roll < MANGROVES : marsh && margin < FRINGE && roll < REEDS;
                tile = plant ? WET_PLANT : overmap::CHANNEL_SHALLOW;
            }
            any |= tile != overmap::CHANNEL_NONE;
        }
    }
    if (!any) r_water.tiles.clear();
}

uint8_t WorldGenerator::road_neighbours(int p_chunk_x, int p_chunk_y) {
    uint8_t bits = 0;
    auto road = [&](int dx, int dy, WorldCoords::NeighborBits bit) {
        const uint16_t id = static_cast<uint16_t>(get_surface_chunk_data(p_chunk_x + dx, p_chunk_y + dy) & WorldCoords::ID_MASK);
        if (chunk_has(id, tag_route)) bits |= bit;
    };
    road(0, -1, WorldCoords::NEIGH_NORTH);
    road(1, 0, WorldCoords::NEIGH_EAST);
    road(0, 1, WorldCoords::NEIGH_SOUTH);
    road(-1, 0, WorldCoords::NEIGH_WEST);
    return bits;
}

// Where a road crosses a river, a bridge deck carries it over the water, or a ford makes a
// band of shallow water with wavy edges.
TileCell WorldGenerator::channel_cell(uint8_t p_channel, int p_x, int p_y, int p_local_x, int p_local_y) const {
    static constexpr int DECK_WIDTH = 5, DECK_FROM = (WorldCoords::CHUNK_SIZE - DECK_WIDTH) / 2;
    static constexpr double FORD_HALF = 6, FORD_WOBBLE = 2.5, FORD_SCALE = 6;
    if (p_channel >= overmap::CHANNEL_SHALLOW && last_crossing_roads) {
        const bool along_x = last_crossing_roads & (WorldCoords::NEIGH_WEST | WorldCoords::NEIGH_EAST);
        const bool along_y = last_crossing_roads & (WorldCoords::NEIGH_NORTH | WorldCoords::NEIGH_SOUTH);
        if (last_bridge) {
            auto on_deck = [](int v) { return v >= DECK_FROM && v < DECK_FROM + DECK_WIDTH; };
            if ((along_x && on_deck(p_local_y)) || (along_y && on_deck(p_local_x))) return {id_bridge};
        } else if (p_channel > overmap::CHANNEL_SHALLOW) {
            const double half = FORD_HALF + FORD_WOBBLE * overmap::simplex2(static_cast<uint32_t>(world_seed), p_x / FORD_SCALE, p_y / FORD_SCALE, 162);
            const double middle = WorldCoords::CHUNK_SIZE / 2.0;
            if ((along_x && std::abs(p_local_y + 0.5 - middle) < half) || (along_y && std::abs(p_local_x + 0.5 - middle) < half)) {
                p_channel = overmap::CHANNEL_SHALLOW;
            }
        }
    }
    if (p_channel == overmap::CHANNEL_STONE) return {channel_tile_ids[overmap::CHANNEL_SHALLOW], channel_tile_ids[p_channel]};
    return {channel_tile_ids[p_channel]};
}

// A field is every chunk of one crop that hangs together; the farm layout parts plots with hedgerows.
uint64_t WorldGenerator::field_label(int p_chunk_x, int p_chunk_y, uint16_t p_chunk_id) {
    static constexpr size_t FIELD_MOST = 4096, LABELS_KEPT = 1 << 16;
    const uint64_t key = WorldCoords::pack_coords(p_chunk_x, p_chunk_y);
    const auto found = field_of_chunk.find(key);
    if (found != field_of_chunk.end()) return found->second;
    if (field_of_chunk.size() >= LABELS_KEPT) field_of_chunk.clear();

    std::vector<Vector2i> chunks{Vector2i(p_chunk_x, p_chunk_y)};
    std::unordered_set<uint64_t> seen{key};
    uint64_t first = key;
    for (size_t i = 0; i < chunks.size() && chunks.size() < FIELD_MOST; i++) {
        static const int SIDES[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        for (const auto& side : SIDES) {
            const Vector2i next = chunks[i] + Vector2i(side[0], side[1]);
            const uint64_t next_key = WorldCoords::pack_coords(next.x, next.y);
            if (seen.count(next_key) || (get_surface_chunk_data(next.x, next.y) & WorldCoords::ID_MASK) != p_chunk_id) continue;
            seen.insert(next_key);
            chunks.push_back(next);
            first = std::min(first, next_key);
        }
    }
    for (const Vector2i& chunk : chunks) field_of_chunk[WorldCoords::pack_coords(chunk.x, chunk.y)] = first;
    return first;
}

FieldRows WorldGenerator::field_rows(int p_chunk_x, int p_chunk_y, uint16_t p_chunk_id) {
    const auto rule = biome_rules.find(p_chunk_id);
    if (rule == biome_rules.end()) return {};
    const uint64_t label = field_label(p_chunk_x, p_chunk_y, p_chunk_id);
    const bool ploughed = p_chunk_id == chunk_of(overmap::Type::PLOUGHED_FIELD);
    FieldRows rows;
    rows.crop = &rule->second;
    rows.gap = ploughed ? id_furrow : id_tilled_soil;
    rows.period = ploughed ? 3 : 4;
    rows.along_x = overmap::unit(static_cast<uint32_t>(world_seed), static_cast<int64_t>(label & 0xffffffff), static_cast<int64_t>(label >> 32), 168) < 0.5;
    return rows;
}

// The chunks around a field or hedgerow, sorted into sides: each field is one, everything off the
// farmland another. Hedgerows take no side.
void WorldGenerator::setup_farmland(int p_chunk_x, int p_chunk_y) {
    static constexpr uint64_t OFF_FARM = UINT64_MAX;
    std::vector<uint64_t> labels;
    last_sides.clear();
    for (int i = 0; i < BLUR_CHUNKS; i++) {
        const int nx = p_chunk_x + i % BLUR_SIDE - BLUR_REACH, ny = p_chunk_y + i / BLUR_SIDE - BLUR_REACH;
        const uint16_t id = static_cast<uint16_t>(get_surface_chunk_data(nx, ny) & WorldCoords::ID_MASK);
        if (id == chunk_of(overmap::Type::HEDGEROW)) {
            last_side_of[i] = -1;
            continue;
        }
        const bool crop = chunk_has(id, tag_crop);
        const uint64_t label = crop ? field_label(nx, ny, id) : OFF_FARM;
        const auto known = std::find(labels.begin(), labels.end(), label);
        last_side_of[i] = static_cast<int8_t>(known - labels.begin());
        if (known != labels.end()) continue;
        labels.push_back(label);
        last_sides.push_back(crop ? field_rows(nx, ny, id) : FieldRows{});
    }
}

TileCell WorldGenerator::crop_cell(const FieldRows& p_rows, int p_x, int p_y) {
    const int across = p_rows.along_x ? p_y : p_x;
    if (((across % p_rows.period) + p_rows.period) % p_rows.period == p_rows.period - 1) return {p_rows.gap};
    return TileCell{id_tilled_soil}.place(pick_weighted_tile(*p_rows.crop, get_hash(p_x, p_y, static_cast<uint32_t>(world_seed))));
}

// Each tile goes to the side that pulls hardest. Where two sides come out about even there is open
// ground, with the crops thinning out towards it, and in a hedgerow chunk a hedge along the very
// line between them, broken by a gap now and then.
TileCell WorldGenerator::farm_cell(int p_x, int p_y, int p_local_x, int p_local_y) {
    static constexpr double MARGIN = 0.17, WOBBLE = 0.07, WOBBLE_SCALE = 10, THINNING = 0.12;
    static constexpr double GAP = 0.62, GAP_SCALE = 7;
    if (last_sides.size() == 1 && last_sides[0].crop) return crop_cell(last_sides[0], p_x, p_y);

    const uint32_t seed = static_cast<uint32_t>(world_seed);
    const SidePull pull = side_pull(last_side_of, p_local_x, p_local_y);
    if (last_hedgerow && overmap::simplex2(seed, p_x / GAP_SCALE, p_y / GAP_SCALE, 169) < GAP) {
        const bool on_line = side_pull(last_side_of, p_local_x + 1, p_local_y).side != pull.side ||
            side_pull(last_side_of, p_local_x, p_local_y + 1).side != pull.side ||
            side_pull(last_side_of, p_local_x + 1, p_local_y + 1).side != pull.side;
        if (on_line) return {ground_tile(*land_at(p_x, p_y).ground, p_x, p_y), id_hedge};
    }
    const double margin = MARGIN + WOBBLE * overmap::simplex2(seed, p_x / WOBBLE_SCALE, p_y / WOBBLE_SCALE, 168);
    if (pull.lead < margin) return last_hedgerow ? hedge_bank_cell(p_x, p_y) : clear_land_cell(p_x, p_y);
    if (pull.side < 0 || !last_sides[pull.side].crop) return land_cell(p_x, p_y);
    const double thin = overmap::unit(seed, p_x, p_y, 169);
    if (pull.lead < margin + THINNING * thin * thin) return clear_land_cell(p_x, p_y);
    return crop_cell(last_sides[pull.side], p_x, p_y);
}

// Ferns, bushes and the odd oak at the foot of a hedge; the hedgerow group's first tile stands for
// bare ground.
TileCell WorldGenerator::hedge_bank_cell(int p_x, int p_y) {
    const BiomeInfo& bank = biome_rules[chunk_of(overmap::Type::HEDGEROW)];
    const uint16_t tile = pick_weighted_tile(bank, get_hash(p_x, p_y, static_cast<uint32_t>(world_seed)));
    const TileCell ground{ground_tile(*land_at(p_x, p_y).ground, p_x, p_y)};
    return tile == bank.ground_tiles[0].id ? ground : TileCell(ground).place(tile);
}

overmap::Type WorldGenerator::route_kind(uint16_t p_chunk_id) const {
    for (overmap::Type type : {overmap::Type::TRAIL, overmap::Type::DIRT_ROAD, overmap::Type::STONE_ROAD}) {
        if (p_chunk_id == chunk_of(type)) return type;
    }
    return overmap::Type::NONE;
}

// Where a path crosses one side of its chunk: the middle, or near it when the next chunk is a
// country path too. Both chunks work it out from the same edge, so the path lines up.
double WorldGenerator::route_crossing(int p_chunk_x, int p_chunk_y, int p_side) {
    static constexpr int SWAY = 3;
    static const int SIDES[4][2] = {{0, -1}, {1, 0}, {0, 1}, {-1, 0}};
    const double mid = WorldCoords::CHUNK_SIZE / 2.0;
    const int nx = p_chunk_x + SIDES[p_side][0], ny = p_chunk_y + SIDES[p_side][1];
    const uint16_t next = static_cast<uint16_t>(get_surface_chunk_data(nx, ny) & WorldCoords::ID_MASK);
    if (route_kind(next) == overmap::Type::NONE) return mid;
    const int ex = std::max(p_chunk_x, nx), ey = std::max(p_chunk_y, ny);
    const double roll = overmap::unit(static_cast<uint32_t>(world_seed), ex, ey, 190 + p_side % 2);
    return mid + std::floor(roll * (2 * SWAY + 1)) - SWAY;
}

// The path runs from each joined side towards the others on smooth curves that bend a little
// with noise. Two sides make one curve through the chunk; one, three or four meet near the middle.
const RoutePath& WorldGenerator::route_path(int p_chunk_x, int p_chunk_y) {
    static constexpr size_t ROUTES_KEPT = 4096;
    static constexpr int STEPS = 24;
    static constexpr double PULL = 8, HUB_SWAY = 2.5, BEND_SCALE = 9;
    static const int SIDES[4][2] = {{0, -1}, {1, 0}, {0, 1}, {-1, 0}};
    using Point = std::array<double, 2>;

    const uint64_t key = WorldCoords::pack_coords(p_chunk_x, p_chunk_y);
    auto it = route_cache.find(key);
    if (it != route_cache.end()) return it->second;
    if (route_cache.size() >= ROUTES_KEPT) {
        route_cache.clear();
        last_chunk_valid = false;
    }
    RoutePath& path = route_cache[key];
    path.kind = route_kind(static_cast<uint16_t>(get_surface_chunk_data(p_chunk_x, p_chunk_y) & WorldCoords::ID_MASK));
    if (path.kind == overmap::Type::NONE) return path;

    const int T = WorldCoords::CHUNK_SIZE;
    Point ends[4], inward[4];
    int joined = 0;
    for (int side = 0; side < 4; side++) {
        const uint16_t next = static_cast<uint16_t>(get_surface_chunk_data(p_chunk_x + SIDES[side][0], p_chunk_y + SIDES[side][1]) & WorldCoords::ID_MASK);
        if (!chunk_has(next, tag_route)) continue;
        const double c = route_crossing(p_chunk_x, p_chunk_y, side);
        ends[joined] = {side == 1 ? T : side == 3 ? 0.0 : c, side == 0 ? 0.0 : side == 2 ? T : c};
        inward[joined] = {-static_cast<double>(SIDES[side][0]), -static_cast<double>(SIDES[side][1])};
        joined++;
    }
    if (joined == 0) return path;

    const uint32_t seed = static_cast<uint32_t>(world_seed);
    const double bend = path.kind == overmap::Type::TRAIL ? 1.6 : path.kind == overmap::Type::DIRT_ROAD ? 1.0 : 0.6;
    std::vector<std::vector<Point>> strands;
    auto curve = [&](const Point& a, const Point& a_in, const Point& b, const Point& b_in) {
        const Point a1 = {a[0] + a_in[0] * PULL, a[1] + a_in[1] * PULL};
        const Point b1 = {b[0] + b_in[0] * PULL, b[1] + b_in[1] * PULL};
        std::vector<Point>& strand = strands.emplace_back();
        for (int k = 0; k <= STEPS; k++) {
            const double t = static_cast<double>(k) / STEPS, u = 1 - t;
            const double w0 = u * u * u, w1 = 3 * u * u * t, w2 = 3 * u * t * t, w3 = t * t * t;
            const double x = w0 * a[0] + w1 * a1[0] + w2 * b1[0] + w3 * b[0];
            const double y = w0 * a[1] + w1 * a1[1] + w2 * b1[1] + w3 * b[1];
            const double wx = static_cast<double>(p_chunk_x) * T + x, wy = static_cast<double>(p_chunk_y) * T + y;
            const double sway = bend * std::sin(Math_PI * t);
            strand.push_back({x + sway * overmap::simplex2(seed, wx / BEND_SCALE, wy / BEND_SCALE, 194),
                y + sway * overmap::simplex2(seed, wx / BEND_SCALE, wy / BEND_SCALE, 195)});
        }
    };
    if (joined == 2) {
        curve(ends[0], inward[0], ends[1], inward[1]);
    } else {
        const Point hub = {T / 2.0 + HUB_SWAY * (2 * overmap::unit(seed, p_chunk_x, p_chunk_y, 192) - 1),
            T / 2.0 + HUB_SWAY * (2 * overmap::unit(seed, p_chunk_x, p_chunk_y, 193) - 1)};
        for (int i = 0; i < joined; i++) curve(ends[i], inward[i], hub, {0, 0});
    }

    path.distance.assign(T * T, std::numeric_limits<float>::max());
    for (int ty = 0; ty < T; ty++) {
        for (int tx = 0; tx < T; tx++) {
            const double px = tx + 0.5, py = ty + 0.5;
            double best = std::numeric_limits<double>::max();
            for (const std::vector<Point>& strand : strands) {
                for (size_t k = 1; k < strand.size(); k++) {
                    const double ax = strand[k - 1][0], ay = strand[k - 1][1];
                    const double dx = strand[k][0] - ax, dy = strand[k][1] - ay;
                    const double len = dx * dx + dy * dy;
                    const double s = len > 0 ? std::clamp(((px - ax) * dx + (py - ay) * dy) / len, 0.0, 1.0) : 0.0;
                    const double ex = ax + s * dx - px, ey = ay + s * dy - py;
                    best = std::min(best, ex * ex + ey * ey);
                }
            }
            path.distance[ty * T + tx] = static_cast<float>(std::sqrt(best));
        }
    }
    path.line = std::move(strands[0]);
    return path;
}

// A trail is one narrow line of dirt that fades out here and there; a dirt road is two wheel
// ruts with the ground left between them; a stone road is a band of flagstones with a few missing. Nothing solid grows right beside any of them.
TileCell WorldGenerator::route_cell(int p_x, int p_y, int p_local_x, int p_local_y) {
    static constexpr double TRAIL_WIDTH = 0.8, TRAIL_GAPS = 0.55, TRAIL_CLEAR = 1.5;
    static constexpr double RUT_INNER = 0.9, RUT_OUTER = 2.0, RUT_BREAKS = 0.7, DIRT_CLEAR = 3;
    static constexpr double STONE_WIDTH = 2.2, STONE_MISSING = 0.05, STONE_CLEAR = 3.5;
    static constexpr double ROUGH = 0.35, ROUGH_SCALE = 3, GAP_SCALE = 8;
    const double d = last_route->distance[p_local_y * WorldCoords::CHUNK_SIZE + p_local_x];
    const uint32_t seed = static_cast<uint32_t>(world_seed);
    const double wx = p_x, wy = p_y;
    const double rough = ROUGH * overmap::simplex2(seed, wx / ROUGH_SCALE, wy / ROUGH_SCALE, 196);
    const double gaps = overmap::simplex2(seed, wx / GAP_SCALE, wy / GAP_SCALE, 197);

    double clear = TRAIL_CLEAR;
    switch (last_route->kind) {
        case overmap::Type::TRAIL:
            if (d < TRAIL_WIDTH + rough && gaps < TRAIL_GAPS) return {id_dirt};
            break;
        case overmap::Type::DIRT_ROAD:
            if (d >= RUT_INNER && d < RUT_OUTER && gaps < RUT_BREAKS) return {id_dirt};
            clear = DIRT_CLEAR;
            break;
        default:
            if (d < STONE_WIDTH + rough) return {overmap::unit(seed, p_x, p_y, 199) < STONE_MISSING ? id_dirt : id_road_flagstone};
            clear = STONE_CLEAR;
            break;
    }
    return d < clear && last_biome_ptr ? clear_land_cell(p_x, p_y) : TileCell{};
}

// Which ground a chunk shows: the wild land under it, rough grass under fields without any, or its own.
uint16_t WorldGenerator::get_ground_id(int p_chunk_x, int p_chunk_y) {
    const uint16_t land_id = get_surface_land_id(p_chunk_x, p_chunk_y);
    if (land_id) return land_id;
    const uint16_t id = static_cast<uint16_t>(get_surface_chunk_data(p_chunk_x, p_chunk_y) & WorldCoords::ID_MASK);
    return chunk_has(id, tag_crop) ? chunk_of(overmap::Type::HEDGEROW) : id;
}

// The kinds of land around a chunk. Water and built-up chunks have none and never blend.
void WorldGenerator::setup_lands(int p_chunk_x, int p_chunk_y) {
    last_lands.clear();
    for (int i = 0; i < BLUR_CHUNKS; i++) {
        const uint16_t id = get_ground_id(p_chunk_x + i % BLUR_SIDE - BLUR_REACH, p_chunk_y + i / BLUR_SIDE - BLUR_REACH);
        const auto rule = biome_rules.find(id);
        last_land_of[i] = -1;
        if (rule == biome_rules.end() || !chunk_has(id, tag_open_ground) || chunk_has(id, tag_water)) continue;
        const auto known = std::find(last_lands.begin(), last_lands.end(), &rule->second);
        last_land_of[i] = static_cast<int8_t>(known - last_lands.begin());
        if (known == last_lands.end()) last_lands.push_back(&rule->second);
    }
    const bool built_up = last_land_of[BLUR_CHUNKS / 2] < 0 && !chunk_has(last_chunk_id, tag_still_water);
    if (built_up) last_lands.clear();
}

// Two lands meet along a wandering line. The ground changes right at it, while what grows on
// either side strays across, less and less with distance.
LandMix WorldGenerator::land_at(int p_x, int p_y) const {
    static constexpr double FADE = 0.29, SWAY = 4, SWAY_SCALE = 16, ROUGH = 1.5, ROUGH_SCALE = 5;
    if (last_lands.empty()) return {last_biome_ptr, last_biome_ptr};
    if (last_lands.size() == 1) return {last_lands[0], last_lands[0]};
    const uint32_t seed = static_cast<uint32_t>(world_seed);
    auto sway = [&](int p_channel) {
        return SWAY * overmap::simplex2(seed, p_x / SWAY_SCALE, p_y / SWAY_SCALE, p_channel) +
            ROUGH * overmap::simplex2(seed, p_x / ROUGH_SCALE, p_y / ROUGH_SCALE, p_channel + 1);
    };
    const int T = WorldCoords::CHUNK_SIZE;
    const SidePull pull = side_pull(last_land_of,
        p_x - WorldCoords::chunk_coord(p_x) * T + sway(200), p_y - WorldCoords::chunk_coord(p_y) * T + sway(202));
    if (pull.side < 0) return {last_biome_ptr, last_biome_ptr};
    const BiomeInfo* land = last_lands[pull.side];
    const bool stray = pull.next >= 0 && overmap::unit(seed, p_x, p_y, 198) < 0.5 * (1 - pull.lead / FADE);
    return {land, stray ? last_lands[pull.next] : land};
}

TileCell WorldGenerator::land_cell(int p_x, int p_y) {
    const LandMix mix = land_at(p_x, p_y);
    const uint16_t tile = pick_weighted_tile(*mix.plants, get_hash(p_x, p_y, static_cast<uint32_t>(world_seed)));
    TileCell cell{ground_tile(*mix.ground, p_x, p_y)};
    return is_ground(*mix.plants, tile) ? cell : cell.place(tile);
}

// The land with nothing solid growing on it.
TileCell WorldGenerator::clear_land_cell(int p_x, int p_y) {
    TileCell cell = land_cell(p_x, p_y);
    const TileInfo* object = TileDb::get_singleton()->get_tile_info(cell.object);
    if (object && object->solid) cell.object = 0;
    return cell;
}

overmap::OvermapGenerator& WorldGenerator::overmap() {
    if (!overmap_generator) {
        overmap_generator = std::make_unique<overmap::OvermapGenerator>(static_cast<uint32_t>(world_seed));
    }
    return *overmap_generator;
}

Vector2i WorldGenerator::get_start_chunk() {
    const overmap::Site* site = overmap().start_site();
    return site ? Vector2i(site->x, site->y) : Vector2i(static_cast<int>(overmap::CENTER_X), static_cast<int>(overmap::CENTER_Y));
}

Dictionary WorldGenerator::get_region_chunk_ids(const Vector2i& p_region_pos) {
    const Region& region = get_region(p_region_pos);
    Dictionary result;
    for (int y = 0; y < WorldCoords::REGION_SIZE; y++) {
        for (int x = 0; x < WorldCoords::REGION_SIZE; x++) {
            const uint32_t packed = region.chunks[y * WorldCoords::REGION_SIZE + x];
            const uint64_t key = WorldCoords::pack_coords(
                p_region_pos.x * WorldCoords::REGION_SIZE + x,
                p_region_pos.y * WorldCoords::REGION_SIZE + y
            );
            result[key] = id_reg->get_string(static_cast<uint16_t>(packed & WorldCoords::ID_MASK));
        }
    }
    return result;
}

PackedInt32Array WorldGenerator::get_region_chunks(const Vector2i& p_region_pos) {
    const Region& region = get_region(p_region_pos);
    PackedInt32Array result;
    result.resize(static_cast<int64_t>(region.chunks.size()));
    for (size_t i = 0; i < region.chunks.size(); i++) {
        result[static_cast<int64_t>(i)] = static_cast<int32_t>(region.chunks[i]);
    }
    return result;
}

Array WorldGenerator::get_built_regions() const {
    Array result;
    for (const auto& pair : regions) {
        result.push_back(WorldCoords::unpack_coords(pair.first));
    }
    return result;
}

Dictionary WorldGenerator::get_world_map() {
    static const char* SITE_TYPES[] = {"city", "town", "village", "stronghold", "barbarian"};
    std::vector<std::array<uint8_t, 3>> type_colours(static_cast<size_t>(overmap::Type::COUNT), {0, 0, 0});
    if (ChunkDb* chunk_db = ChunkDb::get_singleton()) {
        for (size_t i = 0; i < type_colours.size(); i++) {
            const ChunkInfo* info = chunk_db->get_chunk_info(String(overmap::chunk_id(static_cast<overmap::Type>(i))));
            if (!info) continue;
            type_colours[i] = {static_cast<uint8_t>(info->map_color.get_r8()), static_cast<uint8_t>(info->map_color.get_g8()),
                static_cast<uint8_t>(info->map_color.get_b8())};
        }
    }
    const overmap::WorldMap map = overmap().world_map(type_colours);
    PackedByteArray pixels;
    pixels.resize(static_cast<int64_t>(map.rgb.size()));
    std::copy(map.rgb.begin(), map.rgb.end(), pixels.ptrw());

    Array roads;
    for (const overmap::Road& road : overmap().road_list()) {
        PackedVector2Array points;
        for (const auto& [x, y] : road.pts) {
            points.push_back(Vector2(static_cast<real_t>(x), static_cast<real_t>(y)));
        }
        Dictionary entry;
        entry["kind"] = static_cast<int>(road.kind);
        entry["points"] = points;
        roads.push_back(entry);
    }

    Array sites;
    for (const overmap::Site& site : overmap().sites()) {
        Dictionary entry;
        entry["name"] = String::utf8(site.name.c_str());
        entry["type"] = SITE_TYPES[static_cast<int>(site.type)];
        entry["position"] = Vector2i(site.x, site.y);
        sites.push_back(entry);
    }

    Dictionary result;
    result["origin"] = Vector2i(map.x0, map.y0);
    result["cell"] = map.cell;
    result["image"] = Image::create_from_data(map.w, map.h, false, Image::FORMAT_RGB8, pixels);
    result["roads"] = roads;
    result["sites"] = sites;
    return result;
}

int WorldGenerator::get_dungeon_reach_chunks() {
    if (dungeon_reach_chunks >= 0) return dungeon_reach_chunks;
    dungeon_reach_chunks = 0;
    DungeonDb* dungeon_db = DungeonDb::get_singleton();
    if (!dungeon_db) return dungeon_reach_chunks;
    const Array ids = dungeon_db->get_ids();
    for (int i = 0; i < ids.size(); i++) {
        const DungeonInfo* info = dungeon_db->get_dungeon_info(String(ids[i]));
        if (info) dungeon_reach_chunks = std::max(dungeon_reach_chunks, info->radius_chunks + 1);
    }
    return dungeon_reach_chunks;
}

// Dungeons reach under neighbouring regions, so those regions' entrances must be known.
const std::vector<WorldGenerator::DungeonEntranceRef>& WorldGenerator::get_dungeon_entrances_near(int x, int y) {
    const int reach = get_dungeon_reach_chunks();
    const Vector2i from = WorldCoords::region_of_chunk(WorldCoords::chunk_coord(x) - reach, WorldCoords::chunk_coord(y) - reach);
    const Vector2i to = WorldCoords::region_of_chunk(WorldCoords::chunk_coord(x) + reach, WorldCoords::chunk_coord(y) + reach);
    for (int region_y = from.y; region_y <= to.y; region_y++) {
        for (int region_x = from.x; region_x <= to.x; region_x++) {
            get_region(Vector2i(region_x, region_y));
        }
    }
    if (!dungeon_entrance_cache_valid) {
        rebuild_dungeon_entrance_cache();
    }
    return dungeon_entrance_cache;
}

void WorldGenerator::set_biome_chunk_data(int p_chunk_x, int p_chunk_y, int p_z, uint32_t p_data) {
    get_or_create_biome_layer(p_z).overrides[WorldCoords::pack_coords(p_chunk_x, p_chunk_y)] = p_data;
}

void WorldGenerator::stamp_dungeon_layout_biomes(const DungeonLayout& p_layout) {
    if (id_dungeon == 0) return;
    const uint32_t dungeon_data = id_dungeon;

    auto stamp_chunk = [&](int p_chunk_x, int p_chunk_y) {
        set_biome_chunk_data(p_chunk_x, p_chunk_y, p_layout.z, dungeon_data);
    };

    auto stamp_cell = [&](int p_x, int p_y) {
        stamp_chunk(WorldCoords::chunk_coord(p_x), WorldCoords::chunk_coord(p_y));
    };

    for (const PlacedDungeonRoom& room : p_layout.rooms) {
        const int min_cx = WorldCoords::chunk_coord(room.bounds.origin.x);
        const int min_cy = WorldCoords::chunk_coord(room.bounds.origin.y);
        const int max_cx = WorldCoords::chunk_coord(room.bounds.origin.x + room.bounds.size.x - 1);
        const int max_cy = WorldCoords::chunk_coord(room.bounds.origin.y + room.bounds.size.y - 1);
        for (int cy = min_cy; cy <= max_cy; cy++) {
            for (int cx = min_cx; cx <= max_cx; cx++) {
                stamp_chunk(cx, cy);
            }
        }
    }

    auto stamp_cell_set = [&](const std::unordered_set<uint64_t>& p_cells) {
        for (uint64_t key : p_cells) {
            Vector2i cell = WorldCoords::unpack_coords(key);
            stamp_cell(cell.x, cell.y);
        }
    };

    stamp_cell_set(p_layout.corridor_cells);
    stamp_cell_set(p_layout.corridor_wall_cells);
    stamp_cell_set(p_layout.door_cells);
}

void WorldGenerator::reset_dungeon_cache() {
    dungeon_layout_cache.clear();
    dungeon_layout_cache_seed_valid = false;
    dungeon_entrance_cache.clear();
    dungeon_entrance_cache_valid = false;
}

void WorldGenerator::add_region_sewers(const Vector2i& p_region_pos, const Region& p_region) {
    static constexpr uint64_t SEWER_CHUNK_SALT = 0x534557455243484BULL; // "SEWERCHK"
    static constexpr uint64_t SEWER_FEATURE_SALT = 0x5345574645415455ULL; // "SEWFEATU"
    static constexpr uint64_t SEWER_GATE_SALT = 0x5345574741544553ULL; // "SEWGATES"

    if (id_road == 0) return;
    const Vector2i origin = p_region_pos * WorldCoords::REGION_SIZE;
    auto chunk_id_at = [&](int p_x, int p_y) -> uint16_t {
        const int local_x = p_x - origin.x;
        const int local_y = p_y - origin.y;
        if (local_x < 0 || local_y < 0 || local_x >= WorldCoords::REGION_SIZE || local_y >= WorldCoords::REGION_SIZE) {
            return 0;
        }
        return static_cast<uint16_t>(p_region.chunks[local_y * WorldCoords::REGION_SIZE + local_x] & WorldCoords::ID_MASK);
    };

    FeatureDb* feature_db = FeatureDb::get_singleton();
    const FeaturePoolInfo* room_feature_pool = feature_db
        ? feature_db->get_feature_pool("sewer_room_features")
        : nullptr;
    const FeaturePoolInfo* pathway_feature_pool = feature_db
        ? feature_db->get_feature_pool("sewer_pathway_features")
        : nullptr;

    auto is_sewer_route_chunk = [&](int p_x, int p_y) {
        const uint16_t chunk_id = chunk_id_at(p_x, p_y);
        return chunk_id == id_road || chunk_id == id_gate;
    };

    std::vector<uint64_t> region_sewer_keys;
    for (int i = 0; i < WorldCoords::REGION_SIZE * WorldCoords::REGION_SIZE; i++) {
        const Vector2i pos = origin + Vector2i(i % WorldCoords::REGION_SIZE, i / WorldCoords::REGION_SIZE);
        if (!is_sewer_route_chunk(pos.x, pos.y)) continue;
        const uint16_t chunk_id = chunk_id_at(pos.x, pos.y);

        SewerChunkDescriptor descriptor;
        if (is_sewer_route_chunk(pos.x, pos.y - 1)) descriptor.connections |= WorldCoords::NEIGH_NORTH;
        if (is_sewer_route_chunk(pos.x + 1, pos.y)) descriptor.connections |= WorldCoords::NEIGH_EAST;
        if (is_sewer_route_chunk(pos.x, pos.y + 1)) descriptor.connections |= WorldCoords::NEIGH_SOUTH;
        if (is_sewer_route_chunk(pos.x - 1, pos.y)) descriptor.connections |= WorldCoords::NEIGH_WEST;

        descriptor.variant = Rng::at(
            static_cast<uint32_t>(world_seed),
            pos,
            Rng::BIOME,
            SEWER_CHUNK_SALT
        ).state;

        int degree = 0;
        for (int bit = 0; bit < 4; bit++) {
            if ((descriptor.connections & (1 << bit)) != 0) degree++;
        }
        const uint64_t manhole_divisor = degree >= 2 ? 11ULL : 20ULL;
        descriptor.manhole = chunk_id == id_road && degree >= 1 && degree <= 2 && descriptor.variant % manhole_divisor == 0;
        const uint64_t key = WorldCoords::pack_coords(pos.x, pos.y);
        sewer_chunk_cache.emplace(key, descriptor);
        region_sewer_keys.push_back(key);
    }

    auto append_neighbors = [&](uint64_t p_key, std::vector<uint64_t>& r_neighbors) {
        r_neighbors.clear();
        const auto it = sewer_chunk_cache.find(p_key);
        if (it == sewer_chunk_cache.end()) return;
        const Vector2i pos = WorldCoords::unpack_coords(p_key);
        const uint8_t connections = it->second.connections;
        if ((connections & WorldCoords::NEIGH_NORTH) != 0) r_neighbors.push_back(WorldCoords::pack_coords(pos.x, pos.y - 1));
        if ((connections & WorldCoords::NEIGH_EAST) != 0) r_neighbors.push_back(WorldCoords::pack_coords(pos.x + 1, pos.y));
        if ((connections & WorldCoords::NEIGH_SOUTH) != 0) r_neighbors.push_back(WorldCoords::pack_coords(pos.x, pos.y + 1));
        if ((connections & WorldCoords::NEIGH_WEST) != 0) r_neighbors.push_back(WorldCoords::pack_coords(pos.x - 1, pos.y));
    };

    std::unordered_set<uint64_t> visited;
    std::vector<uint64_t> neighbors;
    for (uint64_t start_key : region_sewer_keys) {
        if (!visited.insert(start_key).second) continue;

        std::vector<uint64_t> component;
        std::queue<uint64_t> component_queue;
        component_queue.push(start_key);
        while (!component_queue.empty()) {
            const uint64_t current = component_queue.front();
            component_queue.pop();
            component.push_back(current);
            append_neighbors(current, neighbors);
            for (uint64_t next : neighbors) {
                if (sewer_chunk_cache.find(next) != sewer_chunk_cache.end() && visited.insert(next).second) {
                    component_queue.push(next);
                }
            }
        }

        std::vector<uint64_t> sources;
        for (uint64_t key : component) {
            if (sewer_chunk_cache[key].manhole) sources.push_back(key);
        }
        if (sources.empty() && !component.empty()) {
            uint64_t selected = component.front();
            int selected_rank = -1;
            for (uint64_t key : component) {
                const Vector2i pos = WorldCoords::unpack_coords(key);
                const bool is_road = chunk_id_at(pos.x, pos.y) == id_road;
                int degree = 0;
                for (int bit = 0; bit < 4; bit++) {
                    if ((sewer_chunk_cache[key].connections & (1 << bit)) != 0) degree++;
                }
                const bool supports_edge_access = degree >= 1 && degree <= 2;
                const int rank = is_road ? (supports_edge_access ? 2 : 1) : 0;
                if (rank > selected_rank ||
                    (rank == selected_rank && sewer_chunk_cache[key].variant < sewer_chunk_cache[selected].variant)) {
                    selected = key;
                    selected_rank = rank;
                }
            }
            sewer_chunk_cache[selected].manhole = true;
            sources.push_back(selected);
        }

        std::unordered_map<uint64_t, int> distances;
        std::queue<uint64_t> distance_queue;
        for (uint64_t source : sources) {
            distances[source] = 0;
            distance_queue.push(source);
        }
        int max_distance = 0;
        while (!distance_queue.empty()) {
            const uint64_t current = distance_queue.front();
            distance_queue.pop();
            const int next_distance = distances[current] + 1;
            append_neighbors(current, neighbors);
            for (uint64_t next : neighbors) {
                if (distances.find(next) != distances.end()) continue;
                distances[next] = next_distance;
                max_distance = std::max(max_distance, next_distance);
                distance_queue.push(next);
            }
        }

        uint64_t endpoint = component.front();
        bool endpoint_prefers_low_degree = false;
        for (uint64_t key : component) {
            SewerChunkDescriptor& descriptor = sewer_chunk_cache[key];
            const int distance = distances[key];
            descriptor.danger = max_distance > 0
                ? static_cast<uint8_t>((distance * 100) / max_distance)
                : 0;

            int degree = 0;
            for (int bit = 0; bit < 4; bit++) {
                if ((descriptor.connections & (1 << bit)) != 0) degree++;
            }
            const bool low_degree = degree <= 2;
            const int endpoint_distance = distances[endpoint];
            if ((low_degree && !endpoint_prefers_low_degree) ||
                (low_degree == endpoint_prefers_low_degree && distance > endpoint_distance) ||
                (low_degree == endpoint_prefers_low_degree && distance == endpoint_distance &&
                    descriptor.variant < sewer_chunk_cache[endpoint].variant)) {
                endpoint = key;
                endpoint_prefers_low_degree = low_degree;
            }
        }
        sewer_chunk_cache[endpoint].endpoint = true;

        if (sewer_generator && feature_db) {
            StructureDb* structure_db = s_db ? s_db : StructureDb::get_singleton();
            auto add_feature = [&](uint64_t p_key,
                                   const FeaturePoolInfo* p_pool,
                                   Rng::Seeded& r_rng,
                                   const Vector2i& p_origin,
                                   const Vector2i& p_expected_size,
                                   uint8_t p_rotation,
                                   const char* p_kind) {
                if (!p_pool || !structure_db) return;

                const FeatureEntryInfo* entry = feature_db->pick_weighted_entry(*p_pool, r_rng);
                if (!entry || entry->structure_id.is_empty()) return;

                const StructureInfo* structure = structure_db->get_structure_info(entry->structure_id);
                if (!structure || structure->type != "feature") {
                    UtilityFunctions::push_error(
                        "[WorldGenerator] Sewer ", p_kind, " feature is missing or not type feature: ", entry->structure_id
                    );
                    return;
                }

                const Vector2i placed_size = get_rotated_surface_feature_size(structure->size, p_rotation);
                if (placed_size != p_expected_size) {
                    UtilityFunctions::push_error(
                        "[WorldGenerator] Sewer ", p_kind, " feature must fit ", p_expected_size,
                        ": ", entry->structure_id, " places as ", placed_size
                    );
                    return;
                }

                SewerFeatureInstance instance;
                instance.structure_id = entry->structure_id;
                instance.origin = p_origin;
                instance.source_size = structure->size;
                instance.placed_size = placed_size;
                instance.rotation = p_rotation;
                sewer_feature_cache[p_key].push_back(instance);
            };

            for (uint64_t key : component) {
                const SewerChunkDescriptor& descriptor = sewer_chunk_cache[key];
                const Vector2i chunk_pos = WorldCoords::unpack_coords(key);
                const Vector2i chunk_origin = chunk_pos * WorldCoords::CHUNK_SIZE;

                const SewerRoomPlacement room = sewer_generator->get_room_placement(descriptor);
                if (room.valid) {
                    Rng::Seeded room_rng = Rng::at(
                        static_cast<uint32_t>(world_seed), chunk_pos, Rng::BIOME, SEWER_FEATURE_SALT
                    );
                    add_feature(
                        key,
                        room_feature_pool,
                        room_rng,
                        chunk_origin + Vector2i(room.interior_x, room.interior_y),
                        Vector2i(room.interior_width, room.interior_height),
                        room.rotation,
                        "room"
                    );
                }

                WorldCoords::NeighborBits connected_sides[4];
                int connected_count = 0;
                const WorldCoords::NeighborBits sides[4] = {
                    WorldCoords::NEIGH_NORTH,
                    WorldCoords::NEIGH_EAST,
                    WorldCoords::NEIGH_SOUTH,
                    WorldCoords::NEIGH_WEST
                };
                for (WorldCoords::NeighborBits side : sides) {
                    if ((descriptor.connections & side) != 0) connected_sides[connected_count++] = side;
                }

                Rng::Seeded gate_rng = Rng::at(
                    static_cast<uint32_t>(world_seed), chunk_pos, Rng::BIOME, SEWER_GATE_SALT
                );
                if (!pathway_feature_pool || connected_count < 1 || connected_count > 2 || !gate_rng.chance(0.02f)) {
                    continue;
                }

                const WorldCoords::NeighborBits side = connected_sides[gate_rng.range(0, connected_count - 1)];
                Vector2i local_origin;
                Vector2i placed_size;
                uint8_t rotation = WorldCoords::ROT_SOUTH;
                switch (side) {
                    case WorldCoords::NEIGH_NORTH:
                        local_origin = Vector2i(7, 5);
                        placed_size = Vector2i(10, 1);
                        break;
                    case WorldCoords::NEIGH_EAST:
                        local_origin = Vector2i(18, 7);
                        placed_size = Vector2i(1, 10);
                        rotation = WorldCoords::ROT_WEST;
                        break;
                    case WorldCoords::NEIGH_SOUTH:
                        local_origin = Vector2i(7, 18);
                        placed_size = Vector2i(10, 1);
                        break;
                    case WorldCoords::NEIGH_WEST:
                        local_origin = Vector2i(5, 7);
                        placed_size = Vector2i(1, 10);
                        rotation = WorldCoords::ROT_WEST;
                        break;
                }
                add_feature(
                    key,
                    pathway_feature_pool,
                    gate_rng,
                    chunk_origin + local_origin,
                    placed_size,
                    rotation,
                    "pathway"
                );
            }
        }
    }
}

const SewerChunkDescriptor* WorldGenerator::get_sewer_chunk_descriptor(
    int p_chunk_x,
    int p_chunk_y,
    int p_world_seed
) {
    get_region(WorldCoords::region_of_chunk(p_chunk_x, p_chunk_y));
    const auto it = sewer_chunk_cache.find(WorldCoords::pack_coords(p_chunk_x, p_chunk_y));
    return it != sewer_chunk_cache.end() ? &it->second : nullptr;
}

const WorldGenerator::SewerFeatureInstance* WorldGenerator::get_sewer_feature_instance(
    int x,
    int y,
    int z,
    int world_seed
) {
    if (z != -2) return nullptr;
    get_sewer_chunk_descriptor(WorldCoords::chunk_coord(x), WorldCoords::chunk_coord(y), world_seed);
    const auto it = sewer_feature_cache.find(WorldCoords::pack_coords(
        WorldCoords::chunk_coord(x), WorldCoords::chunk_coord(y)));
    if (it == sewer_feature_cache.end()) return nullptr;

    for (const SewerFeatureInstance& instance : it->second) {
        const int local_x = x - instance.origin.x;
        const int local_y = y - instance.origin.y;
        if (local_x >= 0 && local_y >= 0 && local_x < instance.placed_size.x && local_y < instance.placed_size.y) {
            return &instance;
        }
    }
    return nullptr;
}

TileCell WorldGenerator::get_sewer_cell(int x, int y, int z, int world_seed) {
    if (!sewer_generator || (z != 0 && z != -1 && z != -2)) return {};
    const SewerChunkDescriptor* descriptor = get_sewer_chunk_descriptor(
        WorldCoords::chunk_coord(x),
        WorldCoords::chunk_coord(y),
        world_seed
    );
    if (!descriptor) return {};

    TileCell base;
    const uint16_t base_tile = sewer_generator->get_tile(x, y, z, world_seed, *descriptor);
    if (base_tile != id_void) base = TileCell{id_stone_brick_floor}.place(base_tile);
    const SewerFeatureInstance* feature = get_sewer_feature_instance(x, y, z, world_seed);
    if (feature && s_db) {
        const Vector2i source_pos = resolve_surface_feature_source_pos(
            x - feature->origin.x,
            y - feature->origin.y,
            feature->source_size,
            feature->rotation
        );
        const TileCell feature_cell = s_db->get_cell_at(
            feature->structure_id,
            source_pos.x,
            source_pos.y,
            0,
            get_hash(x, y, static_cast<uint32_t>(world_seed))
        );
        return feature_cell.over(base);
    }
    return base;
}

void WorldGenerator::rebuild_dungeon_entrance_cache() {
    dungeon_entrance_cache.clear();
    dungeon_entrance_cache_valid = true;

    ChunkDb* chunk_db = ChunkDb::get_singleton();
    DungeonDb* dungeon_db = DungeonDb::get_singleton();
    if (!chunk_db || !dungeon_db) return;

    for (const auto& pair : regions) {
        const Vector2i origin = WorldCoords::unpack_coords(pair.first) * WorldCoords::REGION_SIZE;
        const std::vector<uint32_t>& chunks = pair.second.chunks;
        for (size_t i = 0; i < chunks.size(); i++) {
            const uint16_t chunk_id = static_cast<uint16_t>(chunks[i] & WorldCoords::ID_MASK);
            const ChunkInfo* chunk_info = chunk_db->get_chunk_info(chunk_id);
            if (!chunk_info || chunk_info->dungeon_type.is_empty()) continue;

            const DungeonInfo* dungeon_info = dungeon_db->get_dungeon_info(chunk_info->dungeon_type);
            if (!dungeon_info) continue;

            DungeonEntranceRef ref;
            ref.dungeon_type = chunk_info->dungeon_type;
            ref.entrance_chunk = origin + Vector2i(i % WorldCoords::REGION_SIZE, i / WorldCoords::REGION_SIZE);
            ref.start_z = dungeon_info->start_z;
            dungeon_entrance_cache.push_back(ref);
        }
    }
}

void WorldGenerator::setup_biome_rules() {
    if (!biome_rules.empty()) return;

    id_reg = IdRegistry::get_singleton();
    s_db = StructureDb::get_singleton();
    if (!id_reg) return;

    id_void = id_reg->register_string("void");
    id_air = id_reg->register_string("air");
    id_building = id_reg->register_string("building");
    id_road = id_reg->register_string("road");
    id_gate = id_reg->register_string("gate");
    id_alley = id_reg->register_string("alley");
    id_forest = id_reg->register_string("forest");
    for (int i = 0; i < static_cast<int>(overmap::Type::COUNT); i++) {
        overmap_chunk_ids[i] = id_reg->register_string(overmap::chunk_id(static_cast<overmap::Type>(i)));
    }
    const char* channel_names[] = {"void", "wet_earth", "gravel", "shallow_water", "deep_water", "white_water", "river_stone"};
    for (int i = 0; i <= overmap::CHANNEL_STONE; i++) channel_tile_ids[i] = id_reg->register_string(channel_names[i]);
    id_bridge = id_reg->register_string("bridge");
    id_reeds = id_reg->register_string("reeds");
    id_mangrove = id_reg->register_string("mangrove");
    id_hedge = id_reg->register_string("hedge");
    id_tilled_soil = id_reg->register_string("tilled_soil");
    id_furrow = id_reg->register_string("furrow");
    id_plains = id_reg->register_string("plains");
    id_underground_earth = id_reg->register_string("underground_earth");
    id_solid_rock = id_reg->register_string("solid_rock");
    id_road_bricks = id_reg->register_string("road_bricks");
    id_road_flagstone = id_reg->register_string("road_flagstone");
    id_alley_bricks = id_reg->register_string("alley_bricks");
    id_alley_flagstone = id_reg->register_string("alley_flagstone");
    id_dirt = id_reg->register_string("dirt");
    id_crypt_entrance = id_reg->register_string("crypt_entrance");
    id_dungeon = id_reg->register_string("dungeon");
    id_stone_brick_floor = id_reg->register_string("stone_brick_floor");
    id_stone_brick_wall = id_reg->register_string("stone_brick_wall");
    id_dungeon_door = id_reg->register_string("w_door_c");
    id_spider_eggs = id_reg->register_string("spider_eggs");
    id_stone_brick_wall_web = id_reg->register_string("stone_brick_wall_web");
    id_stone_brick_wall_web_thick = id_reg->register_string("stone_brick_wall_web_thick");
    id_stone_brick_floor_web = id_reg->register_string("stone_brick_floor_web");
    id_stone_brick_floor_web_thick = id_reg->register_string("stone_brick_floor_web_thick");

    if (sewer_generator) {
        SewerTileSet sewer_tiles;
        sewer_tiles.void_tile = id_void;
        sewer_tiles.wall = id_stone_brick_wall;
        sewer_tiles.floor = id_stone_brick_floor;
        sewer_tiles.sewage = id_reg->register_string("sewage_shallow");
        sewer_tiles.contaminated_floor = id_reg->register_string("sewage_contaminated");
        sewer_tiles.contaminated_sewage = id_reg->register_string("sewage_contaminated_heavy");
        sewer_tiles.bridge = id_reg->register_string("bridge");
        sewer_tiles.manhole = id_reg->register_string("manhole");
        sewer_tiles.stairs_up = id_reg->register_string("stairs_up");
        sewer_tiles.stairs_down = id_reg->register_string("stairs_down");
        sewer_generator->setup(sewer_tiles);
    }

    TagRegistry* tag_reg = TagRegistry::get_singleton();
    tag_road = tag_reg ? tag_reg->get_tag_id("ROAD") : 0;
    tag_open_ground = tag_reg ? tag_reg->get_tag_id("OPEN_GROUND") : 0;
    tag_water = tag_reg ? tag_reg->get_tag_id("WATER") : 0;
    tag_still_water = tag_reg ? tag_reg->get_tag_id("STILL_WATER") : 0;
    tag_wetland = tag_reg ? tag_reg->get_tag_id("WETLAND") : 0;
    tag_crop = tag_reg ? tag_reg->get_tag_id("CROP") : 0;
    tag_route = tag_reg ? tag_reg->get_tag_id("ROUTE") : 0;

    auto reg_tile_group = [&](const String& name, const String& tile_group_id) {
        uint16_t b_id = id_reg->register_string(name);
        TileGroupDb* tile_group_db = TileGroupDb::get_singleton();
        const TileGroupInfo* tile_group = tile_group_db ? tile_group_db->get_tile_group(tile_group_id) : nullptr;
        if (!tile_group || tile_group->entries.empty() || tile_group->total_weight <= 0) {
            UtilityFunctions::push_error("[WorldGenerator] Missing tile group for biome ", name, ": ", tile_group_id);
            return;
        }

        BiomeInfo info;
        int ground_weight = 0;
        for (const TileGroupEntryInfo& entry : tile_group->entries) {
            if (entry.tile_id == 0 || entry.weight <= 0) continue;
            if (info.ground_tiles.empty() || entry.patch) ground_weight += entry.weight;
            info.ground_tiles.push_back({entry.tile_id, entry.weight});
            info.total_weight += entry.weight;
        }
        if (info.ground_tiles.empty() || info.total_weight <= 0) return;
        for (const TileGroupEntryInfo& entry : tile_group->entries) {
            if (entry.patch && entry.weight > 0 && entry.tile_id != info.ground_tiles[0].id) {
                info.patches.push_back({entry.tile_id, patch_level(static_cast<double>(entry.weight) / ground_weight), entry.patch_size});
            }
        }
        if (name == String("alley")) {
            alley_gap_tiles = info;
        }
        biome_rules[b_id] = info;
    };

    ChunkDb* chunk_db = ChunkDb::get_singleton();
    if (chunk_db) {
        Array chunk_ids = chunk_db->get_ids();
        for (int i = 0; i < chunk_ids.size(); i++) {
            String chunk_id = String(chunk_ids[i]);
            const ChunkInfo* chunk_info = chunk_db->get_chunk_info(chunk_id);
            if (!chunk_info || chunk_info->tile_group.is_empty()) continue;
            reg_tile_group(chunk_id, chunk_info->tile_group);
        }
    }

    auto reg_tiled = [&](const String& name, const String& tile, const String& border) {
        uint16_t b_id = id_reg->register_string(name);
        BiomeInfo info;
        info.ground_tiles.push_back({id_reg->register_string(tile), 100});
        info.total_weight = 100;
        info.auto_tiled = true;
        info.border_tile_id = id_reg->register_string(border);
        biome_rules[b_id] = info;
    };

    reg_tiled("road", "road_bricks", "road_flagstone");
    reg_tiled("alley", "alley_bricks", "alley_flagstone");
}

void WorldGenerator::generate_region(const Vector2i& regionPos, Region& r_region) {
    std::vector<overmap::Type> land;
    const std::vector<overmap::Type> ground = overmap().generate_region(regionPos.x, regionPos.y, &land);
    const int size = WorldCoords::REGION_SIZE;
    auto type_at = [&](int x, int y) { return ground[y * size + x]; };
    // A building faces the street, road or lane beside it.
    auto lot_rotation = [&](int x, int y) -> uint8_t {
        auto faces = [&](int nx, int ny) { return nx >= 0 && ny >= 0 && nx < size && ny < size && overmap::is_frontage(type_at(nx, ny)); };
        if (faces(x, y + 1)) return WorldCoords::ROT_SOUTH;
        if (faces(x, y - 1)) return WorldCoords::ROT_NORTH;
        if (faces(x - 1, y)) return WorldCoords::ROT_WEST;
        if (faces(x + 1, y)) return WorldCoords::ROT_EAST;
        return WorldCoords::ROT_SOUTH;
    };

    struct CityPlacementCandidate {
        Vector2i anchor_chunk;
        Vector2i origin_chunk;
        uint16_t chunk_id = 0;
        String structure_id;
        Vector2i source_size;
        Vector2i placed_size;
        uint8_t rotation = WorldCoords::ROT_SOUTH;
        int footprint_area = 0;
        bool requires_palace_lot = false;
    };
    std::vector<CityPlacementCandidate> placement_candidates;
    ChunkDb* city_chunk_db = ChunkDb::get_singleton();
    const uint16_t city_palace_id = chunk_of(overmap::Type::PALACE);
    if (city_chunk_db && s_db) {
        for (int y = 0; y < size; y++) {
            for (int x = 0; x < size; x++) {
                const overmap::Type type = type_at(x, y);
                const bool camp = type == overmap::Type::BANDIT_CAMP;
                if (!overmap::is_lot(type) && !camp) continue;

                const int gx = regionPos.x * size + x;
                const int gy = regionPos.y * size + y;
                const uint16_t chunk_id = chunk_of(type);
                const ChunkInfo* chunk_info = city_chunk_db->get_chunk_info(chunk_id);
                if (!chunk_info || chunk_info->structure_type.is_empty()) continue;

                const std::vector<String>* structures = s_db->get_structure_ids_by_type(chunk_info->structure_type);
                if (!structures || structures->empty()) continue;
                const uint64_t structure_hash = Rng::hash_pos(static_cast<uint32_t>(world_seed), Vector2i(gx, gy), Rng::BIOME);
                const String structure_id = (*structures)[structure_hash % structures->size()];
                const StructureInfo* structure = s_db->get_structure_info(structure_id);
                if (!structure || structure->size.x <= 0 || structure->size.y <= 0) continue;
                uint8_t rotation = camp ? WorldCoords::ROT_SOUTH : lot_rotation(x, y);
                if (!structure->placement_rotations.empty() && (camp || std::find(structure->placement_rotations.begin(), structure->placement_rotations.end(), rotation) == structure->placement_rotations.end())) {
                    rotation = structure->placement_rotations[structure_hash % structure->placement_rotations.size()];
                }
                const Vector2i placed_size = get_rotated_surface_feature_size(structure->size, rotation);
                const int footprint_width = (placed_size.x + WorldCoords::CHUNK_SIZE - 1) / WorldCoords::CHUNK_SIZE;
                const int footprint_height = (placed_size.y + WorldCoords::CHUNK_SIZE - 1) / WorldCoords::CHUNK_SIZE;
                Vector2i origin_chunk(x, y);
                if (camp) {
                    // The first footprint around the camp that stays on its own chunks.
                    auto fits = [&](int ox, int oy) {
                        for (int dy = 0; dy < footprint_height; dy++) {
                            for (int dx = 0; dx < footprint_width; dx++) {
                                const int cx = ox + dx, cy = oy + dy;
                                if (cx < 0 || cy < 0 || cx >= size || cy >= size || !overmap::is_camp(type_at(cx, cy))) return false;
                            }
                        }
                        return true;
                    };
                    bool found = false;
                    for (int oy = 0; oy < footprint_height && !found; oy++) {
                        for (int ox = 0; ox < footprint_width && !found; ox++) {
                            if (fits(x - ox, y - oy)) {
                                origin_chunk = Vector2i(x - ox, y - oy);
                                found = true;
                            }
                        }
                    }
                    if (!found) continue;
                } else if (rotation == WorldCoords::ROT_SOUTH) {
                    origin_chunk.y -= footprint_height - 1;
                } else if (rotation == WorldCoords::ROT_EAST) {
                    origin_chunk.x -= footprint_width - 1;
                }
                placement_candidates.push_back({
                    Vector2i(x, y), origin_chunk, chunk_id, structure_id, structure->size, placed_size, rotation,
                    footprint_width * footprint_height, false
                });
            }
        }

        const std::vector<String>* palace_structures = s_db->get_structure_ids_by_type("palace");
        if (palace_structures && !palace_structures->empty()) {
            for (int y = 0; y < WorldCoords::REGION_SIZE; y++) {
                for (int x = 0; x < WorldCoords::REGION_SIZE; x++) {
                    if (type_at(x, y) != overmap::Type::PALACE) continue;
                    if ((x > 0 && type_at(x - 1, y) == overmap::Type::PALACE) ||
                        (y > 0 && type_at(x, y - 1) == overmap::Type::PALACE)) {
                        continue;
                    }

                    int palace_width = 0;
                    while (x + palace_width < WorldCoords::REGION_SIZE &&
                           type_at(x + palace_width, y) == overmap::Type::PALACE) {
                        palace_width++;
                    }
                    int palace_height = 0;
                    while (y + palace_height < WorldCoords::REGION_SIZE &&
                           type_at(x, y + palace_height) == overmap::Type::PALACE) {
                        palace_height++;
                    }

                    const Vector2i palace_center(x + palace_width / 2, y + palace_height / 2);
                    const Vector2i global_center(
                        regionPos.x * WorldCoords::REGION_SIZE + palace_center.x,
                        regionPos.y * WorldCoords::REGION_SIZE + palace_center.y
                    );
                    const uint64_t palace_hash = Rng::hash_pos(static_cast<uint32_t>(world_seed), global_center, Rng::BIOME);
                    const String structure_id = (*palace_structures)[palace_hash % palace_structures->size()];
                    const StructureInfo* structure = s_db->get_structure_info(structure_id);
                    if (!structure || structure->size.x <= 0 || structure->size.y <= 0) continue;

                    const uint8_t rotation = WorldCoords::ROT_SOUTH;
                    const Vector2i placed_size = get_rotated_surface_feature_size(structure->size, rotation);
                    const int footprint_width = (placed_size.x + WorldCoords::CHUNK_SIZE - 1) / WorldCoords::CHUNK_SIZE;
                    const int footprint_height = (placed_size.y + WorldCoords::CHUNK_SIZE - 1) / WorldCoords::CHUNK_SIZE;
                    if (footprint_width > palace_width || footprint_height > palace_height) continue;

                    const Vector2i origin_chunk(
                        x + (palace_width - footprint_width) / 2,
                        y + (palace_height - footprint_height) / 2
                    );
                    placement_candidates.push_back({
                        palace_center, origin_chunk, city_palace_id, structure_id, structure->size, placed_size, rotation,
                        footprint_width * footprint_height, true
                    });
                }
            }
        }
    }

    std::sort(placement_candidates.begin(), placement_candidates.end(), [](const CityPlacementCandidate& a, const CityPlacementCandidate& b) {
        if (a.footprint_area != b.footprint_area) return a.footprint_area > b.footprint_area;
        if (a.anchor_chunk.y != b.anchor_chunk.y) return a.anchor_chunk.y < b.anchor_chunk.y;
        return a.anchor_chunk.x < b.anchor_chunk.x;
    });

    std::unordered_map<uint64_t, uint32_t> planned_city_chunks;
    for (const CityPlacementCandidate& candidate : placement_candidates) {
        const int footprint_width = (candidate.placed_size.x + WorldCoords::CHUNK_SIZE - 1) / WorldCoords::CHUNK_SIZE;
        const int footprint_height = (candidate.placed_size.y + WorldCoords::CHUNK_SIZE - 1) / WorldCoords::CHUNK_SIZE;
        bool can_place = true;
        for (int dy = 0; dy < footprint_height && can_place; dy++) {
            for (int dx = 0; dx < footprint_width; dx++) {
                const int x = candidate.origin_chunk.x + dx;
                const int y = candidate.origin_chunk.y + dy;
                if (x < 0 || x >= WorldCoords::REGION_SIZE || y < 0 || y >= WorldCoords::REGION_SIZE ||
                    planned_city_chunks.find(WorldCoords::pack_coords(
                        regionPos.x * WorldCoords::REGION_SIZE + x,
                        regionPos.y * WorldCoords::REGION_SIZE + y
                    )) != planned_city_chunks.end()) {
                    can_place = false;
                    break;
                }

                const overmap::Type lot = type_at(x, y);
                const bool wrong_lot = candidate.requires_palace_lot
                    ? lot != overmap::Type::PALACE
                    : !overmap::is_lot(lot) && !overmap::is_wild_land(lot) && !overmap::is_camp(lot);
                if (wrong_lot) {
                    can_place = false;
                    break;
                }
            }
        }
        if (!can_place) continue;

        CityStructureInstance instance;
        instance.structure_id = candidate.structure_id;
        instance.origin = Vector2i(
            (regionPos.x * WorldCoords::REGION_SIZE + candidate.origin_chunk.x) * WorldCoords::CHUNK_SIZE,
            (regionPos.y * WorldCoords::REGION_SIZE + candidate.origin_chunk.y) * WorldCoords::CHUNK_SIZE
        );
        instance.source_size = candidate.source_size;
        instance.placed_size = candidate.placed_size;
        instance.rotation = candidate.rotation;
        const size_t instance_index = city_structure_instances.size();
        city_structure_instances.push_back(instance);

        const uint32_t packed_chunk = (static_cast<uint32_t>(candidate.rotation) << WorldCoords::ORIENTATION_SHIFT) | candidate.chunk_id;
        for (int dy = 0; dy < footprint_height; dy++) {
            for (int dx = 0; dx < footprint_width; dx++) {
                const int gx = regionPos.x * WorldCoords::REGION_SIZE + candidate.origin_chunk.x + dx;
                const int gy = regionPos.y * WorldCoords::REGION_SIZE + candidate.origin_chunk.y + dy;
                const uint64_t key = WorldCoords::pack_coords(gx, gy);
                planned_city_chunks[key] = packed_chunk;
                city_structure_by_chunk[key] = instance_index;
            }
        }
    }

    r_region.chunks.assign(size * size, 0);
    r_region.land.assign(size * size, 0);
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            const overmap::Type type = type_at(x, y);
            if (land[y * size + x] != overmap::Type::NONE) r_region.land[y * size + x] = chunk_of(land[y * size + x]);
            uint16_t chunk_id = chunk_of(type);
            uint8_t rot = overmap::is_lot(type) ? lot_rotation(x, y) : WorldCoords::ROT_SOUTH;
            const int gx = regionPos.x * size + x;
            const int gy = regionPos.y * size + y;
            auto planned_it = planned_city_chunks.find(WorldCoords::pack_coords(gx, gy));

            if (planned_it != planned_city_chunks.end()) {
                chunk_id = static_cast<uint16_t>(planned_it->second & WorldCoords::ID_MASK);
                rot = static_cast<uint8_t>(planned_it->second >> WorldCoords::ORIENTATION_SHIFT);
            }

            const uint32_t packed_chunk = (static_cast<uint32_t>(rot & WorldCoords::ROTATION_MASK) << WorldCoords::ORIENTATION_SHIFT) | chunk_id;
            r_region.chunks[y * size + x] = packed_chunk;
            if (chunk_id == id_crypt_entrance) {
                set_biome_chunk_data(gx, gy, -1, packed_chunk);
                set_biome_chunk_data(gx, gy, -2, packed_chunk);
            }
        }
    }

    apply_auto_tiling(r_region);
}

void WorldGenerator::apply_auto_tiling(Region& r_region) {
    ChunkDb* chunk_db = ChunkDb::get_singleton();
    TagRegistry* tag_reg = TagRegistry::get_singleton();
    const uint16_t road_tag_id = tag_reg ? tag_reg->get_tag_id("ROAD") : 0;
    const int size = WorldCoords::REGION_SIZE;

    auto id_at = [&](int p_x, int p_y) -> uint16_t {
        if (p_x < 0 || p_y < 0 || p_x >= size || p_y >= size) return 0;
        return static_cast<uint16_t>(r_region.chunks[p_y * size + p_x] & WorldCoords::ID_MASK);
    };

    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            const uint16_t chunk_id = id_at(x, y);
            auto it_rule = biome_rules.find(chunk_id);
            if (it_rule == biome_rules.end() || !it_rule->second.auto_tiled) continue;

            uint32_t mask = 0;
            auto check_neighbor = [&](int p_dx, int p_dy, WorldCoords::NeighborBits p_bit) {
                const uint16_t n_id = id_at(x + p_dx, y + p_dy);
                if (n_id == 0) return;
                const bool connects = n_id == chunk_id ||
                    (chunk_id == id_alley && chunk_db && road_tag_id != 0 && chunk_db->has_tag(n_id, road_tag_id)) ||
                    (chunk_id == id_road && n_id == id_gate);
                if (connects) mask |= p_bit;
            };
            check_neighbor(0, -1, WorldCoords::NEIGH_NORTH);
            check_neighbor(1, 0, WorldCoords::NEIGH_EAST);
            check_neighbor(0, 1, WorldCoords::NEIGH_SOUTH);
            check_neighbor(-1, 0, WorldCoords::NEIGH_WEST);

            uint32_t& packed = r_region.chunks[y * size + x];
            packed = (packed & ~(WorldCoords::NEIGHBOR_MASK << WorldCoords::NEIGHBOR_SHIFT)) | (mask << WorldCoords::NEIGHBOR_SHIFT);
        }
    }
}

// Ground is the group's first tile or one of its patches; each patch grows where its own noise
// is high enough to cover its share of the ground, in clumps several tiles across.
uint16_t WorldGenerator::ground_tile(const BiomeInfo& info, int x, int y) const {
    for (size_t i = 0; i < info.patches.size(); i++) {
        const GroundPatch& patch = info.patches[i];
        if (patch_noise(static_cast<uint32_t>(world_seed), x / patch.size, y / patch.size, PATCH_SALT + static_cast<int>(i) * 2) > patch.level) {
            return patch.id;
        }
    }
    return info.ground_tiles[0].id;
}

bool WorldGenerator::is_ground(const BiomeInfo& p_land, uint16_t p_tile) const {
    return p_tile == p_land.ground_tiles[0].id ||
        std::any_of(p_land.patches.begin(), p_land.patches.end(), [&](const GroundPatch& patch) { return patch.id == p_tile; });
}

uint16_t WorldGenerator::pick_weighted_tile(const BiomeInfo& info, uint32_t hash) {
    if (info.ground_tiles.empty()) return id_void;
    if (info.ground_tiles.size() == 1) return info.ground_tiles[0].id;
    if (info.total_weight <= 0) return info.ground_tiles[0].id;

    uint32_t roll = hash % static_cast<uint32_t>(info.total_weight);
    int cumulative = 0;
    for (const auto& tile : info.ground_tiles) {
        if (tile.weight <= 0) continue;
        cumulative += tile.weight;
        if (roll < (uint32_t)cumulative) return tile.id;
    }
    return info.ground_tiles[0].id;
}

// A group's pick on the group's main ground.
TileCell WorldGenerator::pick_weighted_cell(const BiomeInfo& info, uint32_t hash) {
    if (info.ground_tiles.empty()) return {};
    return TileCell{info.ground_tiles[0].id}.place(pick_weighted_tile(info, hash));
}

TileCell WorldGenerator::get_alley_surface_cell(int p_local_x, int p_local_y, int p_world_x, int p_world_y, int p_world_seed) {
    static constexpr int EDGE_PAVEMENT_WIDTH = 2;
    static constexpr int EDGE_GARDEN_WIDTH = 3;
    static constexpr int INNER_PAVEMENT_WIDTH = 2;
    static constexpr int EDGE_BAND_WIDTH = EDGE_PAVEMENT_WIDTH + EDGE_GARDEN_WIDTH + INNER_PAVEMENT_WIDTH;

    auto garden_cell = [&]() -> TileCell {
        if (alley_gap_tiles.ground_tiles.empty() || alley_gap_tiles.total_weight <= 0) {
            return {id_alley_bricks};
        }
        uint32_t h = get_hash(p_world_x, p_world_y, static_cast<uint32_t>(p_world_seed));
        return pick_weighted_cell(alley_gap_tiles, h);
    };

    const bool north_connected = (last_chunk_neighbors & WorldCoords::NEIGH_NORTH) != 0;
    const bool east_connected = (last_chunk_neighbors & WorldCoords::NEIGH_EAST) != 0;
    const bool south_connected = (last_chunk_neighbors & WorldCoords::NEIGH_SOUTH) != 0;
    const bool west_connected = (last_chunk_neighbors & WorldCoords::NEIGH_WEST) != 0;
    const bool straight_vertical = north_connected && south_connected && !east_connected && !west_connected;
    const bool straight_horizontal = east_connected && west_connected && !north_connected && !south_connected;
    const bool simple_straight = straight_vertical || straight_horizontal;

    auto in_pavement_strip = [&](bool p_connected, int p_edge_dist) -> bool {
        if (p_connected || p_edge_dist >= EDGE_BAND_WIDTH) return false;
        return p_edge_dist < EDGE_PAVEMENT_WIDTH ||
            p_edge_dist >= EDGE_PAVEMENT_WIDTH + EDGE_GARDEN_WIDTH;
    };

    auto in_garden_strip = [&](bool p_connected, int p_edge_dist) -> bool {
        if (p_connected || p_edge_dist >= EDGE_BAND_WIDTH) return false;
        return p_edge_dist >= EDGE_PAVEMENT_WIDTH &&
            p_edge_dist < EDGE_PAVEMENT_WIDTH + EDGE_GARDEN_WIDTH;
    };

    const int west_dist = p_local_x;
    const int east_dist = WorldCoords::CHUNK_SIZE - 1 - p_local_x;
    const int north_dist = p_local_y;
    const int south_dist = WorldCoords::CHUNK_SIZE - 1 - p_local_y;

    ChunkDb* chunk_db = ChunkDb::get_singleton();
    const int chunk_x = WorldCoords::chunk_coord(p_world_x);
    const int chunk_y = WorldCoords::chunk_coord(p_world_y);

    auto get_surface_chunk_id = [&](int p_chunk_x, int p_chunk_y) -> uint16_t {
        return static_cast<uint16_t>(get_surface_chunk_data(p_chunk_x, p_chunk_y) & WorldCoords::ID_MASK);
    };

    auto is_road_network_chunk = [&](uint16_t p_chunk_id) -> bool {
        if (!chunk_db || tag_road == 0 || p_chunk_id == 0) return false;
        return chunk_db->has_tag(p_chunk_id, tag_road);
    };

    auto has_complete_road_network_corner = [&](int p_offset_x, int p_offset_y) -> bool {
        if (!chunk_db || tag_road == 0) return false;

        const uint16_t current_id = get_surface_chunk_id(chunk_x, chunk_y);
        const uint16_t side_x_id = get_surface_chunk_id(chunk_x + p_offset_x, chunk_y);
        const uint16_t side_y_id = get_surface_chunk_id(chunk_x, chunk_y + p_offset_y);
        const uint16_t diagonal_id = get_surface_chunk_id(chunk_x + p_offset_x, chunk_y + p_offset_y);

        const bool has_road = current_id == id_road ||
            side_x_id == id_road ||
            side_y_id == id_road ||
            diagonal_id == id_road;
        return has_road &&
            is_road_network_chunk(current_id) &&
            is_road_network_chunk(side_x_id) &&
            is_road_network_chunk(side_y_id) &&
            is_road_network_chunk(diagonal_id);
    };

    auto compact_corner_cell = [&]() -> TileCell {
        return {id_alley_bricks};
    };

    auto corner_cell = [&](int p_x_edge_dist, int p_y_edge_dist) -> TileCell {
        if (p_x_edge_dist >= EDGE_BAND_WIDTH || p_y_edge_dist >= EDGE_BAND_WIDTH) {
            return {id_alley_bricks};
        }

        const int corner_dist = p_x_edge_dist > p_y_edge_dist ? p_x_edge_dist : p_y_edge_dist;
        if (corner_dist < EDGE_PAVEMENT_WIDTH) return {id_alley_flagstone};
        if (corner_dist < EDGE_PAVEMENT_WIDTH + EDGE_GARDEN_WIDTH) return garden_cell();
        return {id_alley_flagstone};
    };

    if (!simple_straight) {
        if (west_connected && north_connected && west_dist < EDGE_BAND_WIDTH && north_dist < EDGE_BAND_WIDTH) {
            if (has_complete_road_network_corner(-1, -1)) return compact_corner_cell();
            return corner_cell(west_dist, north_dist);
        }
        if (east_connected && north_connected && east_dist < EDGE_BAND_WIDTH && north_dist < EDGE_BAND_WIDTH) {
            if (has_complete_road_network_corner(1, -1)) return compact_corner_cell();
            return corner_cell(east_dist, north_dist);
        }
        if (west_connected && south_connected && west_dist < EDGE_BAND_WIDTH && south_dist < EDGE_BAND_WIDTH) {
            if (has_complete_road_network_corner(-1, 1)) return compact_corner_cell();
            return corner_cell(west_dist, south_dist);
        }
        if (east_connected && south_connected && east_dist < EDGE_BAND_WIDTH && south_dist < EDGE_BAND_WIDTH) {
            if (has_complete_road_network_corner(1, 1)) return compact_corner_cell();
            return corner_cell(east_dist, south_dist);
        }
    }

    if (in_pavement_strip(west_connected, west_dist) ||
        in_pavement_strip(east_connected, east_dist) ||
        in_pavement_strip(north_connected, north_dist) ||
        in_pavement_strip(south_connected, south_dist)) {
        return {id_alley_flagstone};
    }

    const bool west_garden = in_garden_strip(west_connected, west_dist);
    const bool east_garden = in_garden_strip(east_connected, east_dist);
    const bool north_garden = in_garden_strip(north_connected, north_dist);
    const bool south_garden = in_garden_strip(south_connected, south_dist);

    const bool has_building_entrance =
        (west_garden && alley_garden_strip_has_building_entrance(p_local_x, p_local_y, p_world_x, p_world_y, WorldCoords::NEIGH_WEST, p_world_seed)) ||
        (east_garden && alley_garden_strip_has_building_entrance(p_local_x, p_local_y, p_world_x, p_world_y, WorldCoords::NEIGH_EAST, p_world_seed)) ||
        (north_garden && alley_garden_strip_has_building_entrance(p_local_x, p_local_y, p_world_x, p_world_y, WorldCoords::NEIGH_NORTH, p_world_seed)) ||
        (south_garden && alley_garden_strip_has_building_entrance(p_local_x, p_local_y, p_world_x, p_world_y, WorldCoords::NEIGH_SOUTH, p_world_seed));
    if (has_building_entrance) {
        uint32_t h = get_hash(p_world_x, p_world_y, static_cast<uint32_t>(p_world_seed) ^ 0xA11E7u);
        if (h % 100 < 66) {
            return {id_dirt};
        }
    }

    if (west_garden || east_garden || north_garden || south_garden) {
        return garden_cell();
    }

    return {id_alley_bricks};
}

bool WorldGenerator::alley_garden_strip_has_building_entrance(
    int p_local_x,
    int p_local_y,
    int p_world_x,
    int p_world_y,
    WorldCoords::NeighborBits p_side,
    int p_world_seed
) {
    int adjacent_chunk_x = WorldCoords::chunk_coord(p_world_x);
    int adjacent_chunk_y = WorldCoords::chunk_coord(p_world_y);
    uint8_t required_rotation = WorldCoords::ROT_SOUTH;
    int edge_coord = 0;

    switch (p_side) {
        case WorldCoords::NEIGH_WEST:
            adjacent_chunk_x -= 1;
            required_rotation = WorldCoords::ROT_EAST;
            edge_coord = p_local_y;
            break;
        case WorldCoords::NEIGH_EAST:
            adjacent_chunk_x += 1;
            required_rotation = WorldCoords::ROT_WEST;
            edge_coord = p_local_y;
            break;
        case WorldCoords::NEIGH_NORTH:
            adjacent_chunk_y -= 1;
            required_rotation = WorldCoords::ROT_SOUTH;
            edge_coord = p_local_x;
            break;
        case WorldCoords::NEIGH_SOUTH:
            adjacent_chunk_y += 1;
            required_rotation = WorldCoords::ROT_NORTH;
            edge_coord = p_local_x;
            break;
        default:
            return false;
    }

    const uint32_t packed = get_surface_chunk_data(adjacent_chunk_x, adjacent_chunk_y);
    const uint16_t adjacent_chunk_id = static_cast<uint16_t>(packed & WorldCoords::ID_MASK);
    const uint8_t adjacent_rotation = static_cast<uint8_t>((packed >> WorldCoords::ORIENTATION_SHIFT) & WorldCoords::ROTATION_MASK);
    if (adjacent_rotation != required_rotation) return false;

    ChunkDb* chunk_db = ChunkDb::get_singleton();
    const ChunkInfo* chunk_info = chunk_db ? chunk_db->get_chunk_info(adjacent_chunk_id) : nullptr;
    if (!chunk_info || chunk_info->structure_type.is_empty()) return false;

    const int adjacent_world_x = adjacent_chunk_x * WorldCoords::CHUNK_SIZE;
    const int adjacent_world_y = adjacent_chunk_y * WorldCoords::CHUNK_SIZE;
    StructureDb* structure_db = StructureDb::get_singleton();
    String structure_id = get_structure_id_for_cell(adjacent_world_x, adjacent_world_y, p_world_seed);
    const StructureInfo* structure = structure_db ? structure_db->get_structure_info(structure_id) : nullptr;
    if (!structure || structure->entrances.empty()) return false;

    const int max_coord = WorldCoords::CHUNK_SIZE - 1;
    for (int entrance : structure->entrances) {
        if (entrance < 0 || entrance > max_coord) continue;

        int rotated_edge_coord = entrance;
        switch (adjacent_rotation) {
            case WorldCoords::ROT_NORTH:
            case WorldCoords::ROT_EAST:
                rotated_edge_coord = max_coord - entrance;
                break;
            default:
                rotated_edge_coord = entrance;
                break;
        }

        if (edge_coord >= rotated_edge_coord - 1 && edge_coord <= rotated_edge_coord + 1) return true;
    }

    return false;
}

uint32_t WorldGenerator::get_biome_chunk_data(int p_chunk_x, int p_chunk_y, int p_z, int) {
    setup_biome_rules();
    const uint32_t surface_data = get_surface_chunk_data(p_chunk_x, p_chunk_y);
    if (p_z == 0) return surface_data;
    const BiomeLayer* layer = get_biome_layer(p_z);
    if (!layer) return get_default_biome_chunk_data(p_z);

    uint64_t chunk_key = WorldCoords::pack_coords(p_chunk_x, p_chunk_y);
    auto it = layer->overrides.find(chunk_key);
    return it != layer->overrides.end() ? it->second : layer->default_chunk_data;
}

uint16_t WorldGenerator::get_biome_id_for_chunk(int p_chunk_x, int p_chunk_y, int p_z, int p_world_seed) {
    return static_cast<uint16_t>(get_biome_chunk_data(p_chunk_x, p_chunk_y, p_z, p_world_seed) & WorldCoords::ID_MASK);
}

uint16_t WorldGenerator::get_biome_id_for_cell(int x, int y, int z, int world_seed) {
    return get_biome_id_for_chunk(
        WorldCoords::chunk_coord(x), WorldCoords::chunk_coord(y), z, world_seed);
}

bool WorldGenerator::is_city_street(int x, int y) {
    return chunk_has(get_chunk_id_for_cell(x, y), tag_road);
}

uint16_t WorldGenerator::get_chunk_id_for_cell(int x, int y) {
    const uint32_t packed = get_surface_chunk_data(WorldCoords::chunk_coord(x), WorldCoords::chunk_coord(y));
    return static_cast<uint16_t>(packed & WorldCoords::ID_MASK);
}

uint8_t WorldGenerator::get_chunk_rotation_for_cell(int x, int y) {
    const uint32_t packed = get_surface_chunk_data(WorldCoords::chunk_coord(x), WorldCoords::chunk_coord(y));
    return static_cast<uint8_t>((packed >> WorldCoords::ORIENTATION_SHIFT) & WorldCoords::ROTATION_MASK);
}

String WorldGenerator::get_structure_id_for_chunk(uint16_t p_chunk_id) const {
    StructureDb* structure_db = StructureDb::get_singleton();
    ChunkDb* chunk_db = ChunkDb::get_singleton();
    const ChunkInfo* chunk_info = chunk_db ? chunk_db->get_chunk_info(p_chunk_id) : nullptr;
    if (!structure_db || !chunk_info || chunk_info->structure_type.is_empty()) return "";

    const std::vector<String>* structures = structure_db->get_structure_ids_by_type(chunk_info->structure_type);
    if (!structures || structures->empty()) return "";
    return structures->front();
}

String WorldGenerator::get_structure_id_for_cell(int x, int y, int world_seed) {
    return get_structure_id_for_cell(x, y, 0, world_seed);
}

String WorldGenerator::get_structure_id_for_cell(int x, int y, int z, int world_seed) {
    uint16_t chunk_id = get_chunk_id_for_cell(x, y);
    ChunkDb* chunk_db = ChunkDb::get_singleton();
    const ChunkInfo* chunk_info = chunk_db ? chunk_db->get_chunk_info(chunk_id) : nullptr;
    if (!chunk_info || chunk_info->structure_type.is_empty()) return "";

    int cx = (x >= 0) ? (x / WorldCoords::CHUNK_SIZE) : ((x - (WorldCoords::CHUNK_SIZE - 1)) / WorldCoords::CHUNK_SIZE);
    int cy = (y >= 0) ? (y / WorldCoords::CHUNK_SIZE) : ((y - (WorldCoords::CHUNK_SIZE - 1)) / WorldCoords::CHUNK_SIZE);

    StructureDb* structure_db = StructureDb::get_singleton();
    const std::vector<String>* structures = structure_db ? structure_db->get_structure_ids_by_type(chunk_info->structure_type) : nullptr;
    String structure_id;
    if (!structures || structures->empty()) {
        structure_id = "house01";
    } else {
        uint64_t h = Rng::hash_pos(static_cast<uint32_t>(world_seed), Vector2i(cx, cy), Rng::BIOME);
        structure_id = (*structures)[h % structures->size()];
    }

    const StructureInfo* structure = structure_db ? structure_db->get_structure_info(structure_id) : nullptr;
    if (!structure || structure->levels.find(z) == structure->levels.end()) return "";
    return structure_id;
}

TileCell WorldGenerator::get_base_surface_cell(int x, int y, int world_seed) {
    CityStructureContext city_structure = get_city_structure_context(x, y, 0);

    int cx = WorldCoords::chunk_coord(x);
    int cy = WorldCoords::chunk_coord(y);
    uint64_t chunk_key = WorldCoords::pack_coords(cx, cy);

    if (!last_chunk_valid || last_chunk_key != chunk_key) {
        const uint32_t packed = get_surface_chunk_data(cx, cy);
        last_chunk_id = static_cast<uint16_t>(packed & WorldCoords::ID_MASK);
        last_chunk_rotation = static_cast<uint8_t>(packed >> WorldCoords::ORIENTATION_SHIFT);
        last_chunk_neighbors = static_cast<uint8_t>((packed >> WorldCoords::NEIGHBOR_SHIFT) & WorldCoords::NEIGHBOR_MASK);
        last_chunk_key = chunk_key;

        auto it_rule = biome_rules.find(get_ground_id(cx, cy));
        last_biome_ptr = (it_rule != biome_rules.end()) ? &it_rule->second : nullptr;
        setup_lands(cx, cy);
        last_water = get_water(cx, cy, last_chunk_id);
        last_bridge = last_chunk_id == chunk_of(overmap::Type::BRIDGE);
        const bool crossing = last_bridge || last_chunk_id == chunk_of(overmap::Type::FORD);
        last_crossing_roads = last_water && crossing ? road_neighbours(cx, cy) : 0;
        last_hedgerow = last_chunk_id == chunk_of(overmap::Type::HEDGEROW);
        last_farmland = last_biome_ptr && (last_hedgerow || chunk_has(last_chunk_id, tag_crop));
        if (last_farmland) setup_farmland(cx, cy);
        last_route = route_kind(last_chunk_id) != overmap::Type::NONE ? &route_path(cx, cy) : nullptr;
        last_chunk_valid = true;
    }

    const uint16_t chunk_id = last_chunk_id;

    if (chunk_id == id_alley) {
        int lx = x % WorldCoords::CHUNK_SIZE; if (lx < 0) lx += WorldCoords::CHUNK_SIZE;
        int ly = y % WorldCoords::CHUNK_SIZE; if (ly < 0) ly += WorldCoords::CHUNK_SIZE;
        return get_alley_surface_cell(lx, ly, x, y, world_seed);
    }

    if (last_biome_ptr && last_biome_ptr->auto_tiled) {
        int lx = x % WorldCoords::CHUNK_SIZE; if (lx < 0) lx += WorldCoords::CHUNK_SIZE;
        int ly = y % WorldCoords::CHUNK_SIZE; if (ly < 0) ly += WorldCoords::CHUNK_SIZE;
        static constexpr int BORDER_WIDTH = 2;
        bool west = lx < BORDER_WIDTH;
        bool east = lx >= WorldCoords::CHUNK_SIZE - BORDER_WIDTH;
        bool north = ly < BORDER_WIDTH;
        bool south = ly >= WorldCoords::CHUNK_SIZE - BORDER_WIDTH;
        if ((west || east) && (north || south)) return {last_biome_ptr->border_tile_id};
        if ((west && !(last_chunk_neighbors & WorldCoords::NEIGH_WEST)) ||
            (east && !(last_chunk_neighbors & WorldCoords::NEIGH_EAST)) ||
            (north && !(last_chunk_neighbors & WorldCoords::NEIGH_NORTH)) ||
            (south && !(last_chunk_neighbors & WorldCoords::NEIGH_SOUTH))) {
            return {last_biome_ptr->border_tile_id};
        }
    }

    if (city_structure.valid && s_db) {
        const TileCell structure = s_db->get_cell_at(
            city_structure.structure_id,
            city_structure.local_pos.x,
            city_structure.local_pos.y,
            0,
            get_hash(x, y, static_cast<uint32_t>(world_seed))
        );
        if (!last_biome_ptr) return structure;
        return structure.over(pick_weighted_cell(*last_biome_ptr, get_hash(x, y, static_cast<uint32_t>(world_seed))));
    }

    ChunkDb* chunk_db = ChunkDb::get_singleton();
    const ChunkInfo* chunk_info = chunk_db ? chunk_db->get_chunk_info(chunk_id) : nullptr;
    if (chunk_info && !chunk_info->structure_type.is_empty() && s_db) {
        int lx = x % WorldCoords::CHUNK_SIZE; if (lx < 0) lx += WorldCoords::CHUNK_SIZE;
        int ly = y % WorldCoords::CHUNK_SIZE; if (ly < 0) ly += WorldCoords::CHUNK_SIZE;
        int rx = lx, ry = ly;
        int max_coord = WorldCoords::CHUNK_SIZE - 1;
        switch (last_chunk_rotation) {
            case WorldCoords::ROT_WEST: rx = ly; ry = max_coord - lx; break;
            case WorldCoords::ROT_NORTH: rx = max_coord - lx; ry = max_coord - ly; break;
            case WorldCoords::ROT_EAST: rx = max_coord - ly; ry = lx; break;
        }
        String structure_id = get_structure_id_for_cell(x, y, world_seed);
        uint32_t structure_hash = get_hash(x, y, static_cast<uint32_t>(world_seed));
        const TileCell structure = s_db->get_cell_at(structure_id, rx, ry, 0, structure_hash);
        return structure.ground != 0 ? structure : structure.over(get_natural_cell(x, y));
    }
    return get_natural_cell(x, y);
}

// Water, country paths, farmland and wild land, for the chunk get_base_surface_cell last set up.
TileCell WorldGenerator::get_natural_cell(int x, int y) {
    if (last_water) {
        int lx = x % WorldCoords::CHUNK_SIZE; if (lx < 0) lx += WorldCoords::CHUNK_SIZE;
        int ly = y % WorldCoords::CHUNK_SIZE; if (ly < 0) ly += WorldCoords::CHUNK_SIZE;
        const uint8_t water = last_water->tiles[ly * WorldCoords::CHUNK_SIZE + lx];
        if (water == WET_PLANT) return {channel_tile_ids[overmap::CHANNEL_SHALLOW], last_water->plant};
        if (water == SHORE_LAND) {
            if (!last_lands.empty()) return land_cell(x, y);
        } else if (water != overmap::CHANNEL_NONE) {
            return channel_cell(water, x, y, lx, ly);
        }
    }

    if (last_route && !last_route->distance.empty()) {
        int lx = x % WorldCoords::CHUNK_SIZE; if (lx < 0) lx += WorldCoords::CHUNK_SIZE;
        int ly = y % WorldCoords::CHUNK_SIZE; if (ly < 0) ly += WorldCoords::CHUNK_SIZE;
        const TileCell cell = route_cell(x, y, lx, ly);
        if (!cell.empty()) return cell;
    }
    if (last_farmland) {
        int lx = x % WorldCoords::CHUNK_SIZE; if (lx < 0) lx += WorldCoords::CHUNK_SIZE;
        int ly = y % WorldCoords::CHUNK_SIZE; if (ly < 0) ly += WorldCoords::CHUNK_SIZE;
        return farm_cell(x, y, lx, ly);
    }
    if (last_biome_ptr) return land_cell(x, y);

    return {};
}

TileCell WorldGenerator::get_surface_feature_cell_at(
    const String& p_feature_id,
    int p_local_x,
    int p_local_y,
    const Vector2i& p_source_size,
    uint8_t p_rotation,
    uint32_t p_position_hash
) const {
    const Vector2i source_pos = resolve_surface_feature_source_pos(p_local_x, p_local_y, p_source_size, p_rotation);
    return s_db ? s_db->get_cell_at(p_feature_id, source_pos.x, source_pos.y, 0, p_position_hash) : TileCell{};
}

bool WorldGenerator::validate_surface_feature_anchor(
    const String& p_feature_id,
    const Vector2i& p_origin,
    const Vector2i& p_source_size,
    const Vector2i& p_placed_size,
    uint8_t p_rotation,
    int p_world_seed,
    bool p_require_source_chunk,
    int p_source_chunk_x,
    int p_source_chunk_y
) {
    for (int ly = 0; ly < p_placed_size.y; ly++) {
        for (int lx = 0; lx < p_placed_size.x; lx++) {
            const uint32_t feature_hash = get_hash(p_origin.x + lx, p_origin.y + ly, static_cast<uint32_t>(p_world_seed));
            const TileCell feature_cell = get_surface_feature_cell_at(p_feature_id, lx, ly, p_source_size, p_rotation, feature_hash);
            if (feature_cell.empty()) continue;

            const int world_x = p_origin.x + lx;
            const int world_y = p_origin.y + ly;
            if (p_require_source_chunk) {
                if (WorldCoords::chunk_coord(world_x) != p_source_chunk_x
                    || WorldCoords::chunk_coord(world_y) != p_source_chunk_y) {
                    return false;
                }
            }
        }
    }
    return true;
}

bool WorldGenerator::find_feature_at(int x, int y, int z, int world_seed, SurfaceFeatureInstance& r_instance, bool p_include_void_tiles) {
    static constexpr int ROAD_SHOULDER_OFFSET = 3;
    static constexpr int ALLEY_GARDEN_START = 2;
    static constexpr int ALLEY_GARDEN_WIDTH = 3;
    static constexpr uint64_t SURFACE_FEATURE_SALT = 0x5355524645415455ULL; // "SURFEATU"
    static const String ROADSIDE_PLACEMENT = "roadside";
    static const String ALLEY_INLINE_PLACEMENT = "alley_inline";
    static const String FIXED_AREAS_PLACEMENT = "fixed_areas";
    static const String ON_ROUTE_PLACEMENT = "on_route";

    r_instance = SurfaceFeatureInstance();
    setup_biome_rules();

    if (!s_db) return false;

    FeatureDb* feature_db = FeatureDb::get_singleton();
    if (!feature_db) return false;

    ChunkDb* chunk_db = ChunkDb::get_singleton();
    TagRegistry* tag_reg = TagRegistry::get_singleton();
    const uint16_t road_tag_id = tag_reg ? tag_reg->get_tag_id("ROAD") : 0;
    if (!chunk_db) return false;

    const int current_cx = WorldCoords::chunk_coord(x);
    const int current_cy = WorldCoords::chunk_coord(y);

    auto get_chunk_data = [&](int p_chunk_x, int p_chunk_y, uint32_t& r_packed, uint16_t& r_chunk_id, uint8_t& r_neighbor_mask) -> bool {
        r_packed = get_biome_chunk_data(p_chunk_x, p_chunk_y, z, world_seed);
        if (r_packed == 0) return false;
        r_chunk_id = static_cast<uint16_t>(r_packed & WorldCoords::ID_MASK);
        r_neighbor_mask = static_cast<uint8_t>((r_packed >> WorldCoords::NEIGHBOR_SHIFT) & WorldCoords::NEIGHBOR_MASK);
        return true;
    };

    auto candidate_claims_cell = [&](const SurfaceFeatureInstance& p_candidate, int p_world_x, int p_world_y) {
        const int local_x = p_world_x - p_candidate.origin.x;
        const int local_y = p_world_y - p_candidate.origin.y;
        const TileCell feature_cell = get_surface_feature_cell_at(
            p_candidate.feature_id,
            local_x,
            local_y,
            p_candidate.source_size,
            p_candidate.rotation
        );
        if (!feature_cell.empty()) return true;

        const StructureInfo* structure = s_db->get_structure_info(p_candidate.feature_id);
        if (!structure) return false;
        auto level_it = structure->levels.find(0);
        if (level_it == structure->levels.end()) return false;
        const Vector2i source_pos = resolve_surface_feature_source_pos(
            local_x,
            local_y,
            p_candidate.source_size,
            p_candidate.rotation
        );
        for (const StructureRuleInfo& rule : level_it->second.rules) {
            if (rule.type == RuleType::POINT_OF_INTEREST && rule.pos == source_pos) {
                return true;
            }
        }
        return false;
    };

    auto candidates_overlap = [&](const SurfaceFeatureInstance& p_a, const SurfaceFeatureInstance& p_b) {
        const int min_x = p_a.origin.x > p_b.origin.x ? p_a.origin.x : p_b.origin.x;
        const int min_y = p_a.origin.y > p_b.origin.y ? p_a.origin.y : p_b.origin.y;
        const int max_x_a = p_a.origin.x + p_a.placed_size.x;
        const int max_y_a = p_a.origin.y + p_a.placed_size.y;
        const int max_x_b = p_b.origin.x + p_b.placed_size.x;
        const int max_y_b = p_b.origin.y + p_b.placed_size.y;
        const int max_x = max_x_a < max_x_b ? max_x_a : max_x_b;
        const int max_y = max_y_a < max_y_b ? max_y_a : max_y_b;

        if (min_x >= max_x || min_y >= max_y) return false;

        for (int wy = min_y; wy < max_y; wy++) {
            for (int wx = min_x; wx < max_x; wx++) {
                if (!candidate_claims_cell(p_a, wx, wy)) continue;
                if (candidate_claims_cell(p_b, wx, wy)) return true;
            }
        }

        return false;
    };

    // Structure-scoped features are resolved against the complete authored
    // structure layout. This allows one feature to cross chunk boundaries
    // without making the placement rules specific to any one structure type.
    uint32_t current_packed = 0;
    uint16_t current_chunk_id = 0;
    uint8_t current_neighbor_mask = 0;
    if (z == 0 && get_chunk_data(current_cx, current_cy, current_packed, current_chunk_id, current_neighbor_mask)) {
        (void)current_neighbor_mask;
        const ChunkInfo* current_chunk_info = chunk_db->get_chunk_info(current_chunk_id);
        const CityStructureContext owner_context = get_city_structure_context(x, y, z);
        const StructureInfo* owner_structure = owner_context.valid
            ? s_db->get_structure_info(owner_context.structure_id)
            : nullptr;
        bool has_structure_scoped_features = false;
        if (current_chunk_info && owner_structure) {
            for (const ChunkFeatureSpawnInfo& spawn : current_chunk_info->feature_spawns) {
                if (spawn.scope == "structure") {
                    has_structure_scoped_features = true;
                    break;
                }
            }
        }

        if (has_structure_scoped_features) {
            const uint8_t owner_rotation = static_cast<uint8_t>(
                (current_packed >> WorldCoords::ORIENTATION_SHIFT) & WorldCoords::ROTATION_MASK
            );
            const Vector2i owner_local_pos = resolve_surface_feature_placed_pos(
                owner_context.local_pos.x,
                owner_context.local_pos.y,
                owner_structure->size,
                owner_rotation
            );
            const Vector2i owner_origin(x - owner_local_pos.x, y - owner_local_pos.y);
            const Vector2i owner_chunk(
                WorldCoords::chunk_coord(owner_origin.x),
                WorldCoords::chunk_coord(owner_origin.y));
            const uint64_t owner_key = WorldCoords::pack_coords(owner_chunk.x, owner_chunk.y) ^
                static_cast<uint64_t>(owner_context.structure_id.hash());
            const Vector2i rotated_owner_size = get_rotated_surface_feature_size(owner_structure->size, owner_rotation);
            auto validate_structure_feature_anchor = [&](const SurfaceFeatureInstance& p_candidate) {
                for (int ly = 0; ly < p_candidate.placed_size.y; ly++) {
                    for (int lx = 0; lx < p_candidate.placed_size.x; lx++) {
                        const uint32_t feature_hash = get_hash(
                            p_candidate.origin.x + lx,
                            p_candidate.origin.y + ly,
                            static_cast<uint32_t>(world_seed)
                        );
                        const TileCell feature_cell = get_surface_feature_cell_at(
                            p_candidate.feature_id,
                            lx,
                            ly,
                            p_candidate.source_size,
                            p_candidate.rotation,
                            feature_hash
                        );
                        if (feature_cell.empty()) continue;

                        const Vector2i owner_local_pos(
                            p_candidate.origin.x + lx - owner_origin.x,
                            p_candidate.origin.y + ly - owner_origin.y
                        );
                        if (owner_local_pos.x < 0 || owner_local_pos.y < 0 ||
                            owner_local_pos.x >= rotated_owner_size.x || owner_local_pos.y >= rotated_owner_size.y) {
                            return false;
                        }

                        const Vector2i source_pos = resolve_surface_feature_source_pos(
                            owner_local_pos.x,
                            owner_local_pos.y,
                            owner_structure->size,
                            owner_rotation
                        );
                        const TileCell parent = s_db->get_cell_at(
                            owner_context.structure_id,
                            source_pos.x,
                            source_pos.y,
                            0,
                            feature_hash
                        );
                        if (!parent.empty()) return false;
                    }
                }
                return true;
            };
            std::vector<SurfaceFeatureInstance> structure_candidates;
            std::vector<String> unique_feature_ids;
            int structure_candidate_index = 0;

            for (const ChunkFeatureSpawnInfo& spawn : current_chunk_info->feature_spawns) {
                if (spawn.scope != "structure" || spawn.areas.empty()) continue;
                const FeaturePoolInfo* pool = feature_db->get_feature_pool(spawn.pool);
                if (!pool || pool->type != "structure_stamp") continue;

                for (int area_index = 0; area_index < static_cast<int>(spawn.areas.size()); area_index++) {
                    const ChunkFeatureAreaInfo& area = spawn.areas[area_index];
                    for (int candidate_index = 0; candidate_index < spawn.candidates; candidate_index++) {
                        const int rule_index = structure_candidate_index++;
                        Rng::Seeded rng = Rng::at(
                            static_cast<uint32_t>(world_seed),
                            owner_chunk,
                            Rng::BIOME,
                            SURFACE_FEATURE_SALT ^ owner_key ^
                                (static_cast<uint64_t>(rule_index) * 0x9E3779B97F4A7C15ULL)
                        );
                        if (!rng.chance(spawn.chance)) continue;

                        const bool follows_structure = spawn.rotation_mode == "structure" || spawn.rotation_mode == "center";
                        const uint8_t area_rotation = follows_structure ? owner_rotation : WorldCoords::ROT_SOUTH;
                        const uint8_t local_feature_rotation = !area.facing.is_empty()
                            ? parse_feature_facing(area.facing, WorldCoords::ROT_SOUTH)
                            : spawn.rotation_mode == "center"
                                ? get_center_facing_rotation(
                                    area.origin,
                                    area.size,
                                    owner_structure->size
                                )
                                : WorldCoords::ROT_SOUTH;
                        const uint8_t feature_rotation = follows_structure
                            ? compose_surface_feature_rotation(local_feature_rotation, owner_rotation)
                            : WorldCoords::ROT_SOUTH;
                        const Vector2i rotated_area_size = follows_structure
                            ? get_rotated_surface_feature_size(area.size, area_rotation)
                            : area.size;

                        std::vector<const FeatureEntryInfo*> fitting_entries;
                        int fitting_total_weight = 0;
                        for (const FeatureEntryInfo& pool_entry : pool->entries) {
                            if (pool_entry.structure_id.is_empty() || pool_entry.weight <= 0) continue;
                            if (spawn.unique &&
                                std::find(unique_feature_ids.begin(), unique_feature_ids.end(), pool_entry.structure_id) != unique_feature_ids.end()) {
                                continue;
                            }
                            const Vector2i pool_source_size = s_db->get_structure_size(pool_entry.structure_id);
                            if (pool_source_size.x <= 0 || pool_source_size.y <= 0) continue;
                            const Vector2i pool_placed_size = get_rotated_surface_feature_size(
                                pool_source_size,
                                feature_rotation
                            );
                            if (pool_placed_size.x > rotated_area_size.x ||
                                pool_placed_size.y > rotated_area_size.y) {
                                continue;
                            }
                            fitting_entries.push_back(&pool_entry);
                            fitting_total_weight += pool_entry.weight;
                        }
                        if (fitting_entries.empty() || fitting_total_weight <= 0) continue;

                        int fitting_roll = rng.range(1, fitting_total_weight);
                        const FeatureEntryInfo* entry = nullptr;
                        for (const FeatureEntryInfo* pool_entry : fitting_entries) {
                            fitting_roll -= pool_entry->weight;
                            if (fitting_roll <= 0) {
                                entry = pool_entry;
                                break;
                            }
                        }
                        if (!entry) continue;

                        SurfaceFeatureInstance candidate;
                        candidate.chunk_x = owner_chunk.x;
                        candidate.chunk_y = owner_chunk.y;
                        candidate.index = rule_index;
                        candidate.feature_id = entry->structure_id;
                        candidate.unique = spawn.unique;
                        candidate.source_size = s_db->get_structure_size(candidate.feature_id);
                        if (candidate.source_size.x <= 0 || candidate.source_size.y <= 0) continue;

                        candidate.rotation = feature_rotation;
                        candidate.placed_size = get_rotated_surface_feature_size(candidate.source_size, candidate.rotation);
                        if (candidate.placed_size.x > rotated_area_size.x ||
                            candidate.placed_size.y > rotated_area_size.y) {
                            continue;
                        }
                        const Vector2i rotated_area_origin = follows_structure
                            ? rotate_layout_pos(area.origin, area.size, owner_structure->size, area_rotation)
                            : area.origin;
                        candidate.origin = owner_origin + rotated_area_origin;
                        if (!validate_surface_feature_anchor(
                                candidate.feature_id,
                                candidate.origin,
                                candidate.source_size,
                                candidate.placed_size,
                                candidate.rotation,
                                world_seed,
                                false,
                                owner_chunk.x,
                                owner_chunk.y)) {
                            continue;
                        }
                        if (!validate_structure_feature_anchor(candidate)) continue;

                        if (candidate.unique && std::find(unique_feature_ids.begin(), unique_feature_ids.end(), candidate.feature_id) != unique_feature_ids.end()) {
                            continue;
                        }
                        bool overlaps = false;
                        for (const SurfaceFeatureInstance& prior : structure_candidates) {
                            if (candidates_overlap(candidate, prior)) {
                                overlaps = true;
                                break;
                            }
                        }
                        if (overlaps) continue;

                        if (candidate.unique) unique_feature_ids.push_back(candidate.feature_id);
                        structure_candidates.push_back(candidate);
                    }
                }
            }

            for (const SurfaceFeatureInstance& candidate : structure_candidates) {
                if (x < candidate.origin.x || x >= candidate.origin.x + candidate.placed_size.x ||
                    y < candidate.origin.y || y >= candidate.origin.y + candidate.placed_size.y) {
                    continue;
                }
                const int local_x = x - candidate.origin.x;
                const int local_y = y - candidate.origin.y;
                const uint32_t feature_hash = get_hash(x, y, static_cast<uint32_t>(world_seed));
                const TileCell feature_cell = get_surface_feature_cell_at(
                    candidate.feature_id,
                    local_x,
                    local_y,
                    candidate.source_size,
                    candidate.rotation,
                    feature_hash
                );
                if (p_include_void_tiles || !feature_cell.empty()) {
                    r_instance = candidate;
                    return true;
                }
            }
        }
    }

    auto placement_is_available = [&](int p_chunk_x, int p_chunk_y, const String& p_placement, uint16_t p_chunk_id, uint8_t p_neighbor_mask, const ChunkFeatureSpawnInfo& p_spawn) -> bool {
        const bool north_south = (p_neighbor_mask & WorldCoords::NEIGH_NORTH) || (p_neighbor_mask & WorldCoords::NEIGH_SOUTH);
        const bool east_west = (p_neighbor_mask & WorldCoords::NEIGH_EAST) || (p_neighbor_mask & WorldCoords::NEIGH_WEST);
        if (p_placement == ROADSIDE_PLACEMENT) {
            return road_tag_id != 0 && chunk_db->has_tag(p_chunk_id, road_tag_id) && (north_south || east_west);
        }
        if (p_placement == ALLEY_INLINE_PLACEMENT) {
            return p_chunk_id == id_alley && (north_south || east_west);
        }
        if (p_placement == FIXED_AREAS_PLACEMENT) {
            return !p_spawn.areas.empty();
        }
        if (p_placement == ON_ROUTE_PLACEMENT) {
            return !route_path(p_chunk_x, p_chunk_y).line.empty();
        }
        return false;
    };

    auto spawn_expanded_count = [&](int p_chunk_x, int p_chunk_y, uint16_t p_chunk_id, uint8_t p_neighbor_mask, const ChunkFeatureSpawnInfo& p_spawn) -> int {
        if (p_spawn.scope == "structure") return 0;
        if (!placement_is_available(p_chunk_x, p_chunk_y, p_spawn.placement, p_chunk_id, p_neighbor_mask, p_spawn)) return 0;
        const int area_count = p_spawn.placement == FIXED_AREAS_PLACEMENT ? static_cast<int>(p_spawn.areas.size()) : 1;
        return p_spawn.candidates * area_count;
    };

    auto feature_candidate_count_for_chunk = [&](int p_chunk_x, int p_chunk_y) -> int {
        uint32_t packed = 0;
        uint16_t chunk_id = 0;
        uint8_t neighbor_mask = 0;
        if (!get_chunk_data(p_chunk_x, p_chunk_y, packed, chunk_id, neighbor_mask)) return 0;

        const ChunkInfo* chunk_info = chunk_db->get_chunk_info(chunk_id);
        if (!chunk_info) return 0;

        int count = 0;
        for (const ChunkFeatureSpawnInfo& spawn : chunk_info->feature_spawns) {
            count += spawn_expanded_count(p_chunk_x, p_chunk_y, chunk_id, neighbor_mask, spawn);
        }
        return count;
    };

    auto build_candidate = [&](int p_chunk_x, int p_chunk_y, int p_index) -> SurfaceFeatureInstance {
        SurfaceFeatureInstance candidate;
        candidate.chunk_x = p_chunk_x;
        candidate.chunk_y = p_chunk_y;
        candidate.index = p_index;

        uint32_t packed = 0;
        uint16_t chunk_id = 0;
        uint8_t neighbor_mask = 0;
        if (!get_chunk_data(p_chunk_x, p_chunk_y, packed, chunk_id, neighbor_mask)) return candidate;
        const uint8_t chunk_rotation = static_cast<uint8_t>((packed >> WorldCoords::ORIENTATION_SHIFT) & WorldCoords::ROTATION_MASK);

        const ChunkInfo* chunk_info = chunk_db->get_chunk_info(chunk_id);
        if (!chunk_info) return candidate;

        const ChunkFeatureSpawnInfo* spawn_info = nullptr;
        int local_index = p_index;
        for (const ChunkFeatureSpawnInfo& spawn : chunk_info->feature_spawns) {
            const int expanded_count = spawn_expanded_count(p_chunk_x, p_chunk_y, chunk_id, neighbor_mask, spawn);
            if (expanded_count <= 0) continue;
            if (local_index < expanded_count) {
                spawn_info = &spawn;
                break;
            }
            local_index -= expanded_count;
        }
        if (!spawn_info) return candidate;

        Rng::Seeded rng = Rng::at(
            static_cast<uint32_t>(world_seed),
            Vector2i(p_chunk_x, p_chunk_y),
            Rng::BIOME,
            SURFACE_FEATURE_SALT + static_cast<uint64_t>(p_index) * 0x9E3779B97F4A7C15ULL
        );
        if (!rng.chance(spawn_info->chance)) return candidate;

        const FeaturePoolInfo* pool = feature_db->get_feature_pool(spawn_info->pool);
        if (!pool || pool->type != "structure_stamp") return candidate;
        const FeatureEntryInfo* entry = feature_db->pick_weighted_entry(*pool, rng);
        if (!entry || entry->structure_id.is_empty()) return candidate;

        candidate.feature_id = entry->structure_id;
        candidate.unique = spawn_info->unique;
        candidate.source_size = s_db->get_structure_size(candidate.feature_id);
        if (candidate.source_size.x <= 0 || candidate.source_size.y <= 0) return candidate;

        const int chunk_world_x = p_chunk_x * WorldCoords::CHUNK_SIZE;
        const int chunk_world_y = p_chunk_y * WorldCoords::CHUNK_SIZE;
        int anchor_x = chunk_world_x;
        int anchor_y = chunk_world_y;

        if (spawn_info->placement == FIXED_AREAS_PLACEMENT) {
            const int area_index = local_index / spawn_info->candidates;
            if (area_index < 0 || area_index >= static_cast<int>(spawn_info->areas.size())) return candidate;
            const ChunkFeatureAreaInfo& area = spawn_info->areas[area_index];

            const bool follows_chunk_area = spawn_info->rotation_mode == "chunk" || spawn_info->rotation_mode == "center";
            const uint8_t area_rotation = follows_chunk_area ? chunk_rotation : WorldCoords::ROT_SOUTH;
            const uint8_t local_feature_rotation = !area.facing.is_empty()
                ? parse_feature_facing(area.facing, WorldCoords::ROT_SOUTH)
                : spawn_info->rotation_mode == "center"
                    ? get_center_facing_rotation(
                        area.origin,
                        area.size,
                        Vector2i(WorldCoords::CHUNK_SIZE, WorldCoords::CHUNK_SIZE)
                    )
                    : WorldCoords::ROT_SOUTH;

            candidate.rotation = compose_surface_feature_rotation(local_feature_rotation, area_rotation);
            const Vector2i rotated_area_origin = follows_chunk_area
                ? rotate_chunk_local_pos(area.origin, area.size, area_rotation)
                : area.origin;
            candidate.placed_size = get_rotated_surface_feature_size(candidate.source_size, candidate.rotation);
            const Vector2i rotated_area_size = follows_chunk_area
                ? get_rotated_surface_feature_size(area.size, area_rotation)
                : area.size;
            if (candidate.placed_size.x > rotated_area_size.x ||
                candidate.placed_size.y > rotated_area_size.y) {
                return candidate;
            }

            anchor_x += rotated_area_origin.x;
            anchor_y += rotated_area_origin.y;
            candidate.require_source_chunk = true;
        } else if (spawn_info->placement == ON_ROUTE_PLACEMENT) {
            const std::vector<std::array<double, 2>>& line = route_path(p_chunk_x, p_chunk_y).line;
            const int count = static_cast<int>(line.size());
            const int k = rng.range(count / 3, count * 2 / 3);
            const double dx = line[k + 1][0] - line[k - 1][0], dy = line[k + 1][1] - line[k - 1][1];
            const bool flipped = rng.range(0, 1) == 1;
            candidate.rotation = std::abs(dx) >= std::abs(dy)
                ? (flipped ? WorldCoords::ROT_NORTH : WorldCoords::ROT_SOUTH)
                : (flipped ? WorldCoords::ROT_WEST : WorldCoords::ROT_EAST);
            candidate.placed_size = get_rotated_surface_feature_size(candidate.source_size, candidate.rotation);
            if (candidate.placed_size.x > WorldCoords::CHUNK_SIZE || candidate.placed_size.y > WorldCoords::CHUNK_SIZE) return candidate;
            anchor_x += std::clamp(static_cast<int>(std::lround(line[k][0] - candidate.placed_size.x / 2.0)), 0, WorldCoords::CHUNK_SIZE - candidate.placed_size.x);
            anchor_y += std::clamp(static_cast<int>(std::lround(line[k][1] - candidate.placed_size.y / 2.0)), 0, WorldCoords::CHUNK_SIZE - candidate.placed_size.y);
            candidate.require_source_chunk = true;
        } else {
            const bool north_south = (neighbor_mask & WorldCoords::NEIGH_NORTH) || (neighbor_mask & WorldCoords::NEIGH_SOUTH);
            const bool east_west = (neighbor_mask & WorldCoords::NEIGH_EAST) || (neighbor_mask & WorldCoords::NEIGH_WEST);
            const bool west_open = (neighbor_mask & WorldCoords::NEIGH_WEST) == 0;
            const bool east_open = (neighbor_mask & WorldCoords::NEIGH_EAST) == 0;
            const bool north_open = (neighbor_mask & WorldCoords::NEIGH_NORTH) == 0;
            const bool south_open = (neighbor_mask & WorldCoords::NEIGH_SOUTH) == 0;
            const bool can_place_vertical = north_south && (west_open || east_open);
            const bool can_place_horizontal = east_west && (north_open || south_open);
            if (!can_place_vertical && !can_place_horizontal) return candidate;

            const bool place_horizontal = can_place_vertical && can_place_horizontal
                ? rng.range(0, 1) == 1
                : can_place_horizontal;
            const bool flipped = rng.range(0, 1) == 1;
            candidate.rotation = place_horizontal
                ? (flipped ? WorldCoords::ROT_NORTH : WorldCoords::ROT_SOUTH)
                : (flipped ? WorldCoords::ROT_WEST : WorldCoords::ROT_EAST);
            candidate.placed_size = get_rotated_surface_feature_size(candidate.source_size, candidate.rotation);
            if (candidate.placed_size.x > WorldCoords::CHUNK_SIZE || candidate.placed_size.y > WorldCoords::CHUNK_SIZE) return candidate;

            if (spawn_info->placement == ALLEY_INLINE_PLACEMENT) {
                if (!place_horizontal) {
                    const bool use_far_side = west_open && east_open ? rng.range(0, 1) == 1 : east_open;
                    candidate.rotation = use_far_side ? WorldCoords::ROT_WEST : WorldCoords::ROT_EAST;
                    candidate.placed_size = get_rotated_surface_feature_size(candidate.source_size, candidate.rotation);
                    if (candidate.placed_size.x > ALLEY_GARDEN_WIDTH) return candidate;
                    const int centered_offset = (ALLEY_GARDEN_WIDTH - candidate.placed_size.x) / 2;
                    anchor_x += use_far_side
                        ? WorldCoords::CHUNK_SIZE - ALLEY_GARDEN_START - ALLEY_GARDEN_WIDTH + centered_offset
                        : ALLEY_GARDEN_START + centered_offset;
                    anchor_y += rng.range(0, WorldCoords::CHUNK_SIZE - candidate.placed_size.y);
                } else {
                    const bool use_far_side = north_open && south_open ? rng.range(0, 1) == 1 : south_open;
                    candidate.rotation = use_far_side ? WorldCoords::ROT_NORTH : WorldCoords::ROT_SOUTH;
                    candidate.placed_size = get_rotated_surface_feature_size(candidate.source_size, candidate.rotation);
                    if (candidate.placed_size.y > ALLEY_GARDEN_WIDTH) return candidate;
                    const int centered_offset = (ALLEY_GARDEN_WIDTH - candidate.placed_size.y) / 2;
                    anchor_x += rng.range(0, WorldCoords::CHUNK_SIZE - candidate.placed_size.x);
                    anchor_y += use_far_side
                        ? WorldCoords::CHUNK_SIZE - ALLEY_GARDEN_START - ALLEY_GARDEN_WIDTH + centered_offset
                        : ALLEY_GARDEN_START + centered_offset;
                }
                candidate.require_source_chunk = true;
            } else {
                const int shoulder_nudge = rng.range(-1, 1);
                if (!place_horizontal) {
                    const bool use_far_side = west_open && east_open ? rng.range(0, 1) == 1 : east_open;
                    candidate.rotation = use_far_side
                        ? WorldCoords::ROT_WEST
                        : WorldCoords::ROT_EAST;
                    candidate.placed_size = get_rotated_surface_feature_size(
                        candidate.source_size, candidate.rotation);
                    anchor_x += use_far_side
                        ? WorldCoords::CHUNK_SIZE - ROAD_SHOULDER_OFFSET - candidate.placed_size.x - shoulder_nudge
                        : ROAD_SHOULDER_OFFSET + shoulder_nudge;
                    anchor_y += rng.range(0, WorldCoords::CHUNK_SIZE - candidate.placed_size.y);
                } else {
                    const bool use_far_side = north_open && south_open ? rng.range(0, 1) == 1 : south_open;
                    candidate.rotation = use_far_side
                        ? WorldCoords::ROT_NORTH
                        : WorldCoords::ROT_SOUTH;
                    candidate.placed_size = get_rotated_surface_feature_size(
                        candidate.source_size, candidate.rotation);
                    anchor_x += rng.range(0, WorldCoords::CHUNK_SIZE - candidate.placed_size.x);
                    anchor_y += use_far_side
                        ? WorldCoords::CHUNK_SIZE - ROAD_SHOULDER_OFFSET - candidate.placed_size.y - shoulder_nudge
                        : ROAD_SHOULDER_OFFSET + shoulder_nudge;
                }
            }
        }

        candidate.origin = Vector2i(anchor_x, anchor_y);
        candidate.valid = true;
        return candidate;
    };

    auto candidate_has_priority = [](const SurfaceFeatureInstance& p_a, const SurfaceFeatureInstance& p_b) -> bool {
        if (p_a.chunk_y != p_b.chunk_y) return p_a.chunk_y < p_b.chunk_y;
        if (p_a.chunk_x != p_b.chunk_x) return p_a.chunk_x < p_b.chunk_x;
        return p_a.index < p_b.index;
    };

    auto is_blocked_by_prior_candidate = [&](const SurfaceFeatureInstance& p_candidate) -> bool {
        for (int cy = p_candidate.chunk_y - 1; cy <= p_candidate.chunk_y + 1; cy++) {
            for (int cx = p_candidate.chunk_x - 1; cx <= p_candidate.chunk_x + 1; cx++) {
                const int candidate_count = feature_candidate_count_for_chunk(cx, cy);
                for (int index = 0; index < candidate_count; index++) {
                    SurfaceFeatureInstance prior = build_candidate(cx, cy, index);
                    if (!prior.valid || !candidate_has_priority(prior, p_candidate)) continue;
                    if (!validate_surface_feature_anchor(prior.feature_id, prior.origin, prior.source_size, prior.placed_size, prior.rotation, world_seed, prior.require_source_chunk, prior.chunk_x, prior.chunk_y)) continue;
                    if (p_candidate.unique &&
                        prior.chunk_x == p_candidate.chunk_x &&
                        prior.chunk_y == p_candidate.chunk_y &&
                        prior.feature_id == p_candidate.feature_id) {
                        return true;
                    }
                    if (candidates_overlap(p_candidate, prior)) {
                        return true;
                    }
                }
            }
        }

        return false;
    };

    for (int oy = -1; oy <= 1; oy++) {
        for (int ox = -1; ox <= 1; ox++) {
            const int anchor_cx = current_cx + ox;
            const int anchor_cy = current_cy + oy;

            const int candidate_count = feature_candidate_count_for_chunk(anchor_cx, anchor_cy);
            for (int candidate = 0; candidate < candidate_count; candidate++) {
                SurfaceFeatureInstance placed = build_candidate(anchor_cx, anchor_cy, candidate);
                if (!placed.valid) continue;

                if (x >= placed.origin.x && x < placed.origin.x + placed.placed_size.x &&
                    y >= placed.origin.y && y < placed.origin.y + placed.placed_size.y) {
                    if (!validate_surface_feature_anchor(placed.feature_id, placed.origin, placed.source_size, placed.placed_size, placed.rotation, world_seed, placed.require_source_chunk, placed.chunk_x, placed.chunk_y)) {
                        continue;
                    }
                    if (is_blocked_by_prior_candidate(placed)) {
                        continue;
                    }

                    const int local_x = x - placed.origin.x;
                    const int local_y = y - placed.origin.y;
                    const uint32_t feature_hash = get_hash(x, y, static_cast<uint32_t>(world_seed));
                    const TileCell feature_cell = get_surface_feature_cell_at(placed.feature_id, local_x, local_y, placed.source_size, placed.rotation, feature_hash);
                    if (p_include_void_tiles || !feature_cell.empty()) {
                        r_instance = placed;
                        return true;
                    }
                }
            }
        }
    }

    return false;
}

TileCell WorldGenerator::get_feature_cell(int x, int y, int z, int world_seed) {
    SurfaceFeatureInstance instance;
    if (!find_feature_at(x, y, z, world_seed, instance)) {
        return {};
    }

    const int local_x = x - instance.origin.x;
    const int local_y = y - instance.origin.y;
    const uint32_t feature_hash = get_hash(x, y, static_cast<uint32_t>(world_seed));
    return get_surface_feature_cell_at(instance.feature_id, local_x, local_y, instance.source_size, instance.rotation, feature_hash);
}

TileCell WorldGenerator::get_dungeon_layout_cell(const DungeonLayout& p_layout, int x, int y, bool p_include_dynamic) const {
    if (!p_layout.might_contain(x, y)) {
        return {};
    }
    const uint16_t floor_tile = p_layout.floor_tile_id != 0 ? p_layout.floor_tile_id : id_stone_brick_floor;
    const uint16_t wall_tile = p_layout.wall_tile_id != 0 ? p_layout.wall_tile_id : id_stone_brick_wall;

    if (p_include_dynamic) {
        auto dynamic_it = p_layout.dynamic_tiles.find(dungeon_dynamic_cell_key(x, y));
        if (dynamic_it != p_layout.dynamic_tiles.end()) {
            const TileCell cell = get_dungeon_layout_cell(p_layout, x, y, false);
            return TileCell{cell.ground != 0 ? cell.ground : floor_tile}.place(dynamic_it->second);
        }
    }

    for (int room_index = 0; room_index < (int)p_layout.rooms.size(); room_index++) {
        const PlacedDungeonRoom& room = p_layout.rooms[room_index];
        if (!DungeonGenerator::rect_has_point(room.bounds, x, y)) continue;

        const bool is_door = DungeonGenerator::room_boundary_has_point(room.bounds, x, y) && p_layout.has_door(x, y);
        if (is_door) {
            return {id_dungeon_door};
        }
        if (!room.structure_id.is_empty()) {
            StructureDb* structure_db = s_db ? s_db : StructureDb::get_singleton();
            const Vector2i source_size = structure_db ? structure_db->get_structure_size(room.structure_id) : room.bounds.size;
            const Vector2i source_pos = resolve_surface_feature_source_pos(
                x - room.bounds.origin.x,
                y - room.bounds.origin.y,
                source_size,
                room.rotation
            );
            const TileCell cell = structure_db ? structure_db->get_cell_at(room.structure_id, source_pos.x, source_pos.y, 0) : TileCell{};
            return cell.object != 0 ? cell.over({floor_tile}) : cell;
        }
        if (DungeonGenerator::room_boundary_has_point(room.bounds, x, y)) {
            return {wall_tile};
        }
        return {floor_tile};
    }

    if (p_layout.has_corridor(x, y)) {
        return {floor_tile};
    }
    if (p_layout.has_corridor_wall(x, y)) {
        return {p_layout.natural_walls ? id_void : wall_tile};
    }
    return {};
}

namespace {

static constexpr uint64_t DUNGEON_DYNAMIC_FEATURE_SALT = 0x44594E44554E4654ULL; // "DYNDUNFT"
static constexpr uint64_t SPIDER_NEST_SALT = 0x535049444E455354ULL; // "SPIDNEST"
static constexpr int SPIDER_NEST_CENTER_RADIUS = 4;
static constexpr int SPIDER_NEST_EGG_RADIUS = 2;
static constexpr float SPIDER_NEST_CENTER_THICK_CHANCE = 0.66f;
static constexpr float SPIDER_NEST_CENTER_NORMAL_CHANCE = 0.2f;
static constexpr float SPIDER_NEST_OUTER_THICK_CHANCE = 0.25f;
static constexpr float SPIDER_NEST_OUTER_NORMAL_CHANCE = 0.25f;
static constexpr float SPIDER_NEST_CENTER_WALL_ERODE_CHANCE = 0.6f;

struct SpiderNestArea {
    std::vector<Vector2i> floor_cells;
    std::vector<Vector2i> wall_cells;
    std::vector<Vector2i> center_floor_cells;
};

struct DynamicDungeonFeatureArea {
    Vector2i center;
    int radius = 0;
};

struct DynamicDungeonFeatureCenter {
    Vector2i pos;
    int distance_from_entrance = 0;
};

static float distance_sq_float(int p_dx, int p_dy) {
    return static_cast<float>(p_dx * p_dx + p_dy * p_dy);
}

static int distance_sq_int(const Vector2i& p_a, const Vector2i& p_b) {
    const int dx = p_a.x - p_b.x;
    const int dy = p_a.y - p_b.y;
    return dx * dx + dy * dy;
}

static int max_int(int p_a, int p_b) {
    return p_a > p_b ? p_a : p_b;
}

static Vector2i dungeon_rect_center(const DungeonRect& p_rect) {
    return Vector2i(
        p_rect.origin.x + p_rect.size.x / 2,
        p_rect.origin.y + p_rect.size.y / 2
    );
}

static uint64_t dynamic_feature_instance_salt(int p_feature_index, int p_instance_index) {
    return DUNGEON_DYNAMIC_FEATURE_SALT ^
        (static_cast<uint64_t>(p_feature_index + 1) * 0x9E3779B97F4A7C15ULL) ^
        (static_cast<uint64_t>(p_instance_index + 1) * 0xBF58476D1CE4E5B9ULL);
}

static bool dynamic_area_overlaps(
    const std::vector<DynamicDungeonFeatureArea>& p_placed_areas,
    const Vector2i& p_center,
    int p_radius
) {
    for (const DynamicDungeonFeatureArea& placed : p_placed_areas) {
        const int min_distance = p_radius + placed.radius + 2;
        if (distance_sq_int(p_center, placed.center) <= min_distance * min_distance) {
            return true;
        }
    }
    return false;
}

static bool cave_center_is_reserved_by_room(const DungeonLayout& p_layout, const Vector2i& p_center, int p_radius) {
    for (const PlacedDungeonRoom& room : p_layout.rooms) {
        const Vector2i center = dungeon_rect_center(room.bounds);
        const int room_radius = max_int(room.bounds.size.x, room.bounds.size.y) / 2;
        const int min_distance = p_radius + room_radius + 2;
        if (distance_sq_int(p_center, center) <= min_distance * min_distance) {
            return true;
        }
    }
    return false;
}

}

void WorldGenerator::try_place_dynamic_dungeon_features(
    DungeonLayout& r_layout,
    const DungeonInfo& p_info,
    int p_world_seed
) {
    if (p_info.dynamic_features.empty()) {
        return;
    }

    std::vector<DynamicDungeonFeatureArea> placed_areas;
    const Vector2i entrance_origin(
        r_layout.entrance_chunk.x * WorldCoords::CHUNK_SIZE,
        r_layout.entrance_chunk.y * WorldCoords::CHUNK_SIZE
    );
    const Vector2i entrance_center = entrance_origin + Vector2i(WorldCoords::CHUNK_SIZE / 2, WorldCoords::CHUNK_SIZE / 2);

    auto add_spider_nest = [&](const DungeonDynamicFeatureInfo& p_feature, const Vector2i& p_center, int p_feature_index, int p_instance_index) -> bool {
        if (dynamic_area_overlaps(placed_areas, p_center, p_feature.radius_max)) {
            return false;
        }

        int placed_radius = 0;
        if (!try_place_spider_nest(
                r_layout,
                p_world_seed,
                p_center,
                p_feature.radius_min,
                p_feature.radius_max,
                p_feature.egg_count_min,
                p_feature.egg_count_max,
                dynamic_feature_instance_salt(p_feature_index, p_instance_index),
                placed_radius
            )) {
            return false;
        }

        placed_areas.push_back(DynamicDungeonFeatureArea{p_center, placed_radius});
        return true;
    };

    for (int feature_index = 0; feature_index < static_cast<int>(p_info.dynamic_features.size()); feature_index++) {
        const DungeonDynamicFeatureInfo& feature = p_info.dynamic_features[feature_index];
        if (feature.type != "spider_nest") {
            continue;
        }

        Rng::Seeded rng = Rng::at(
            static_cast<uint32_t>(p_world_seed),
            r_layout.entrance_chunk,
            Rng::BIOME,
            dynamic_feature_instance_salt(feature_index, 0)
        );

        if (feature.placement == "room_random") {
            for (int room_index = 0; room_index < static_cast<int>(r_layout.rooms.size()); room_index++) {
                if (!rng.chance(feature.chance)) continue;

                const PlacedDungeonRoom& room = r_layout.rooms[room_index];
                std::vector<Vector2i> candidate_centers;
                candidate_centers.reserve(room.bounds.size.x * room.bounds.size.y);
                for (int y = room.bounds.origin.y; y < room.bounds.origin.y + room.bounds.size.y; y++) {
                    for (int x = room.bounds.origin.x; x < room.bounds.origin.x + room.bounds.size.x; x++) {
                        const uint16_t floor_tile = r_layout.floor_tile_id != 0 ? r_layout.floor_tile_id : id_stone_brick_floor;
                        if (get_dungeon_layout_cell(r_layout, x, y, false).top() == floor_tile) {
                            candidate_centers.push_back(Vector2i(x, y));
                        }
                    }
                }
                if (candidate_centers.empty()) {
                    continue;
                }

                const Vector2i center = candidate_centers[rng.range(0, static_cast<int>(candidate_centers.size()) - 1)];
                add_spider_nest(feature, center, feature_index, room_index + 1);
            }
            continue;
        }

        const int target_count = rng.range(feature.count_min, feature.count_max);
        if (target_count <= 0 || !rng.chance(feature.chance)) {
            continue;
        }

        if (feature.placement == "cave_scattered") {
            std::vector<Vector2i> candidate_centers;
            candidate_centers.reserve(r_layout.cave_chamber_centers.size());
            const uint16_t floor_tile = r_layout.floor_tile_id != 0 ? r_layout.floor_tile_id : id_stone_brick_floor;
            for (int i = 0; i < static_cast<int>(r_layout.cave_chamber_centers.size()); i++) {
                if (i == 0) continue;

                const Vector2i center = r_layout.cave_chamber_centers[i];
                if (cave_center_is_reserved_by_room(r_layout, center, feature.radius_max)) {
                    continue;
                }
                if (get_dungeon_layout_cell(r_layout, center.x, center.y, false).top() != floor_tile) {
                    continue;
                }
                candidate_centers.push_back(center);
            }

            int placed_count = 0;
            int instance_index = 0;
            while (placed_count < target_count && !candidate_centers.empty()) {
                const int picked_index = rng.range(0, static_cast<int>(candidate_centers.size()) - 1);
                const Vector2i center = candidate_centers[picked_index];
                candidate_centers.erase(candidate_centers.begin() + picked_index);

                if (add_spider_nest(feature, center, feature_index, ++instance_index)) {
                    placed_count++;
                }
            }
            continue;
        }

        if (feature.placement == "end") {
            std::vector<DynamicDungeonFeatureCenter> candidate_centers;
            candidate_centers.reserve(r_layout.rooms.size());
            for (const PlacedDungeonRoom& room : r_layout.rooms) {
                const Vector2i center = dungeon_rect_center(room.bounds);
                candidate_centers.push_back(DynamicDungeonFeatureCenter{center, distance_sq_int(center, entrance_center)});
            }

            std::sort(candidate_centers.begin(), candidate_centers.end(), [](const DynamicDungeonFeatureCenter& p_a, const DynamicDungeonFeatureCenter& p_b) {
                return p_a.distance_from_entrance > p_b.distance_from_entrance;
            });

            int placed_count = 0;
            for (int i = 0; i < static_cast<int>(candidate_centers.size()) && placed_count < target_count; i++) {
                if (add_spider_nest(feature, candidate_centers[i].pos, feature_index, i + 1)) {
                    placed_count++;
                }
            }
        }
    }
}

bool WorldGenerator::try_place_spider_nest(
    DungeonLayout& r_layout,
    int p_world_seed,
    const Vector2i& p_center,
    int p_radius_min,
    int p_radius_max,
    int p_egg_count_min,
    int p_egg_count_max,
    uint64_t p_salt,
    int& r_placed_radius
) {
    Rng::Seeded rng = Rng::at(
        static_cast<uint32_t>(p_world_seed),
        r_layout.entrance_chunk,
        Rng::BIOME,
        SPIDER_NEST_SALT ^ p_salt
    );

    const uint16_t floor_tile = r_layout.floor_tile_id != 0 ? r_layout.floor_tile_id : id_stone_brick_floor;
    const uint16_t wall_tile = r_layout.wall_tile_id != 0 ? r_layout.wall_tile_id : id_stone_brick_wall;
    const int radius = rng.range(p_radius_min, p_radius_max);
    r_placed_radius = radius;
    SpiderNestArea area;

    for (int y = p_center.y - radius - 1; y <= p_center.y + radius + 1; y++) {
        for (int x = p_center.x - radius - 1; x <= p_center.x + radius + 1; x++) {
            const int dx = x - p_center.x;
            const int dy = y - p_center.y;
            const float noise = rng.unit() * 1.6f - 0.8f;
            const float rough_radius = static_cast<float>(radius) + noise;
            if (distance_sq_float(dx, dy) > rough_radius * rough_radius) {
                continue;
            }

            const uint16_t tile_id = get_dungeon_layout_cell(r_layout, x, y, false).top();
            if (tile_id == floor_tile) {
                Vector2i cell(x, y);
                area.floor_cells.push_back(cell);
                if (dx * dx + dy * dy <= SPIDER_NEST_EGG_RADIUS * SPIDER_NEST_EGG_RADIUS) {
                    area.center_floor_cells.push_back(cell);
                }
            } else if (tile_id == wall_tile || (r_layout.natural_walls && r_layout.has_corridor_wall(x, y))) {
                const bool near_center = dx * dx + dy * dy <= SPIDER_NEST_CENTER_RADIUS * SPIDER_NEST_CENTER_RADIUS;
                if (near_center && rng.chance(SPIDER_NEST_CENTER_WALL_ERODE_CHANCE)) {
                    Vector2i cell(x, y);
                    area.floor_cells.push_back(cell);
                    if (dx * dx + dy * dy <= SPIDER_NEST_EGG_RADIUS * SPIDER_NEST_EGG_RADIUS) {
                        area.center_floor_cells.push_back(cell);
                    }
                } else {
                    area.wall_cells.push_back(Vector2i(x, y));
                }
            }
        }
    }
    if (area.floor_cells.empty() && area.wall_cells.empty()) {
        return false;
    }

    auto pick_web_tile = [&](uint16_t p_normal_tile_id, uint16_t p_thick_tile_id, bool p_near_center) -> uint16_t {
        const float roll = rng.unit();
        const float thick_chance = p_near_center ? SPIDER_NEST_CENTER_THICK_CHANCE : SPIDER_NEST_OUTER_THICK_CHANCE;
        const float normal_chance = p_near_center ? SPIDER_NEST_CENTER_NORMAL_CHANCE : SPIDER_NEST_OUTER_NORMAL_CHANCE;
        if (roll < thick_chance) {
            return p_thick_tile_id;
        }
        if (roll < thick_chance + normal_chance) {
            return p_normal_tile_id;
        }
        return 0;
    };

    for (const Vector2i& cell : area.wall_cells) {
        const int dx = cell.x - p_center.x;
        const int dy = cell.y - p_center.y;
        const bool near_center = dx * dx + dy * dy <= SPIDER_NEST_CENTER_RADIUS * SPIDER_NEST_CENTER_RADIUS;
        const uint16_t web_tile_id = pick_web_tile(id_stone_brick_wall_web, id_stone_brick_wall_web_thick, near_center);
        if (web_tile_id != 0) {
            r_layout.dynamic_tiles[dungeon_dynamic_cell_key(cell.x, cell.y)] = web_tile_id;
        }
    }

    for (const Vector2i& cell : area.floor_cells) {
        const int dx = cell.x - p_center.x;
        const int dy = cell.y - p_center.y;
        const bool near_center = dx * dx + dy * dy <= SPIDER_NEST_CENTER_RADIUS * SPIDER_NEST_CENTER_RADIUS;
        const uint16_t web_tile_id = pick_web_tile(id_stone_brick_floor_web, id_stone_brick_floor_web_thick, near_center);
        if (web_tile_id != 0) {
            r_layout.dynamic_tiles[dungeon_dynamic_cell_key(cell.x, cell.y)] = web_tile_id;
        }
    }

    std::vector<Vector2i> egg_candidates = area.center_floor_cells.empty() ? area.floor_cells : area.center_floor_cells;
    const int egg_count = std::min(rng.range(p_egg_count_min, p_egg_count_max), static_cast<int>(egg_candidates.size()));
    for (int i = 0; i < egg_count; i++) {
        const int picked_index = rng.range(0, static_cast<int>(egg_candidates.size()) - 1);
        const Vector2i picked = egg_candidates[picked_index];
        r_layout.dynamic_tiles[dungeon_dynamic_cell_key(picked.x, picked.y)] = id_spider_eggs;
        egg_candidates.erase(egg_candidates.begin() + picked_index);
        if (egg_candidates.empty()) break;
    }

    return true;
}

DungeonLayout* WorldGenerator::get_or_create_dungeon_layout(
    const String& p_dungeon_type,
    const Vector2i& p_entrance_chunk,
    int p_world_seed
) {
    if (!dungeon_layout_cache_seed_valid || dungeon_layout_cache_seed != p_world_seed) {
        dungeon_layout_cache.clear();
        dungeon_layout_cache_seed = p_world_seed;
        dungeon_layout_cache_seed_valid = true;
    }

    const uint64_t key = WorldCoords::pack_coords(p_entrance_chunk.x, p_entrance_chunk.y);
    auto it = dungeon_layout_cache.find(key);
    if (it != dungeon_layout_cache.end()) {
        return &it->second;
    }

    DungeonDb* dungeon_db = DungeonDb::get_singleton();
    const DungeonInfo* info = dungeon_db ? dungeon_db->get_dungeon_info(p_dungeon_type) : nullptr;
    if (!info) {
        return nullptr;
    }

    DungeonLayout layout;
    if (info->generator == "room_graph") {
        layout = DungeonGenerator::build_layout(*info, p_entrance_chunk, p_world_seed);
    } else if (info->generator == "cave_graph") {
        layout = CaveGenerator::build_layout(*info, p_entrance_chunk, p_world_seed);
    } else if (info->generator == "mine_graph") {
        layout = MineGenerator::build_layout(*info, p_entrance_chunk, p_world_seed);
    } else {
        return nullptr;
    }
    try_place_dynamic_dungeon_features(layout, *info, p_world_seed);
    stamp_dungeon_layout_biomes(layout);
    auto inserted = dungeon_layout_cache.emplace(key, layout);
    return &inserted.first->second;
}

TileCell WorldGenerator::get_dungeon_cell(int x, int y, int z, int world_seed) {
    if (!dungeon_layout_cache_seed_valid || dungeon_layout_cache_seed != world_seed) {
        dungeon_layout_cache.clear();
        dungeon_layout_cache_seed = world_seed;
        dungeon_layout_cache_seed_valid = true;
    }

    auto cell_from_layout = [&](const DungeonLayout& p_layout) -> TileCell {
        if (p_layout.z != z || !p_layout.might_contain(x, y)) {
            return {};
        }
        return get_dungeon_layout_cell(p_layout, x, y, true);
    };

    for (const auto& pair : dungeon_layout_cache) {
        const TileCell cell = cell_from_layout(pair.second);
        if (!cell.empty()) {
            return cell;
        }
    }

    for (const DungeonEntranceRef& entrance : get_dungeon_entrances_near(x, y)) {
        if (entrance.start_z != z) continue;

        DungeonLayout* layout = get_or_create_dungeon_layout(entrance.dungeon_type, entrance.entrance_chunk, world_seed);
        if (!layout) continue;

        const TileCell cell = cell_from_layout(*layout);
        if (!cell.empty()) {
            return cell;
        }
    }

    return {};
}

DungeonStructureContext WorldGenerator::get_dungeon_structure_context(int x, int y, int z, int world_seed) {
    setup_biome_rules();

    if (const SewerFeatureInstance* feature = get_sewer_feature_instance(x, y, z, world_seed)) {
        DungeonStructureContext context;
        context.valid = true;
        context.structure_id = feature->structure_id;
        context.local_pos = resolve_surface_feature_source_pos(
            x - feature->origin.x,
            y - feature->origin.y,
            feature->source_size,
            feature->rotation
        );
        context.local_z = 0;
        context.origin = Vector3i(feature->origin.x, feature->origin.y, z);
        return context;
    }

    if (!dungeon_layout_cache_seed_valid || dungeon_layout_cache_seed != world_seed) {
        dungeon_layout_cache.clear();
        dungeon_layout_cache_seed = world_seed;
        dungeon_layout_cache_seed_valid = true;
    }

    auto context_from_layout = [&](const DungeonLayout& p_layout) -> DungeonStructureContext {
        DungeonStructureContext context;
        if (p_layout.z != z || !p_layout.might_contain(x, y)) {
            return context;
        }

        for (const PlacedDungeonRoom& room : p_layout.rooms) {
            if (room.structure_id.is_empty()) continue;
            if (!DungeonGenerator::rect_has_point(room.bounds, x, y)) continue;

            context.valid = true;
            context.structure_id = room.structure_id;
            StructureDb* structure_db = s_db ? s_db : StructureDb::get_singleton();
            const Vector2i source_size = structure_db ? structure_db->get_structure_size(room.structure_id) : room.bounds.size;
            context.local_pos = resolve_surface_feature_source_pos(
                x - room.bounds.origin.x,
                y - room.bounds.origin.y,
                source_size,
                room.rotation
            );
            context.local_z = 0;
            context.origin = Vector3i(room.bounds.origin.x, room.bounds.origin.y, p_layout.z);
            return context;
        }

        return context;
    };

    for (const auto& pair : dungeon_layout_cache) {
        DungeonStructureContext context = context_from_layout(pair.second);
        if (context.valid) {
            return context;
        }
    }

    for (const DungeonEntranceRef& entrance : get_dungeon_entrances_near(x, y)) {
        if (entrance.start_z != z) continue;

        DungeonLayout* layout = get_or_create_dungeon_layout(entrance.dungeon_type, entrance.entrance_chunk, world_seed);
        if (!layout) continue;

        DungeonStructureContext context = context_from_layout(*layout);
        if (context.valid) {
            return context;
        }
    }

    return DungeonStructureContext{};
}

SurfaceFeatureContext WorldGenerator::get_surface_feature_context(int x, int y, int z, int world_seed) {
    setup_biome_rules();

    SurfaceFeatureInstance instance;
    if (!find_feature_at(x, y, z, world_seed, instance, true)) {
        return SurfaceFeatureContext{};
    }

    const int local_x = x - instance.origin.x;
    const int local_y = y - instance.origin.y;
    const Vector2i source_pos = resolve_surface_feature_source_pos(local_x, local_y, instance.source_size, instance.rotation);

    SurfaceFeatureContext context;
    context.valid = true;
    context.structure_id = instance.feature_id;
    context.local_pos = source_pos;
    context.local_z = 0;
    context.origin = Vector3i(instance.origin.x, instance.origin.y, z);
    return context;
}

CityStructureContext WorldGenerator::get_city_structure_context(int x, int y, int z) {
    const int chunk_x = WorldCoords::chunk_coord(x);
    const int chunk_y = WorldCoords::chunk_coord(y);
    get_region(WorldCoords::region_of_chunk(chunk_x, chunk_y));
    const uint64_t chunk_key = WorldCoords::pack_coords(chunk_x, chunk_y);
    auto index_it = city_structure_by_chunk.find(chunk_key);
    if (index_it == city_structure_by_chunk.end() || index_it->second >= city_structure_instances.size()) {
        return CityStructureContext{};
    }

    const CityStructureInstance& instance = city_structure_instances[index_it->second];
    const StructureInfo* structure = s_db ? s_db->get_structure_info(instance.structure_id) : nullptr;
    if (!structure || structure->levels.find(z) == structure->levels.end()) {
        return CityStructureContext{};
    }
    const int local_x = x - instance.origin.x;
    const int local_y = y - instance.origin.y;
    CityStructureContext context;
    context.valid = true;
    context.structure_id = instance.structure_id;
    context.local_z = z;
    context.origin = Vector3i(instance.origin.x, instance.origin.y, 0);
    context.local_pos = Vector2i(-1, -1);
    if (local_x < 0 || local_y < 0 || local_x >= instance.placed_size.x || local_y >= instance.placed_size.y) {
        return context;
    }

    const Vector2i source_pos = resolve_surface_feature_source_pos(local_x, local_y, instance.source_size, instance.rotation);
    if (source_pos.x < 0 || source_pos.y < 0 || source_pos.x >= instance.source_size.x || source_pos.y >= instance.source_size.y) {
        return context;
    }

    context.local_pos = source_pos;
    return context;
}

String WorldGenerator::get_dungeon_type_for_cell(int x, int y, int z, int world_seed) {
    setup_biome_rules();

    if (z == -2 && !get_sewer_cell(x, y, z, world_seed).empty()) {
        return "sewer";
    }

    if (!dungeon_layout_cache_seed_valid || dungeon_layout_cache_seed != world_seed) {
        dungeon_layout_cache.clear();
        dungeon_layout_cache_seed = world_seed;
        dungeon_layout_cache_seed_valid = true;
    }

    auto type_from_layout = [&](const DungeonLayout& p_layout) -> String {
        if (p_layout.z != z || !p_layout.might_contain(x, y)) {
            return "";
        }
        return get_dungeon_layout_cell(p_layout, x, y, true).empty() ? String() : p_layout.dungeon_type;
    };

    for (const auto& pair : dungeon_layout_cache) {
        String dungeon_type = type_from_layout(pair.second);
        if (!dungeon_type.is_empty()) {
            return dungeon_type;
        }
    }

    for (const DungeonEntranceRef& entrance : get_dungeon_entrances_near(x, y)) {
        if (entrance.start_z != z) continue;

        DungeonLayout* layout = get_or_create_dungeon_layout(entrance.dungeon_type, entrance.entrance_chunk, world_seed);
        if (layout) {
            String dungeon_type = type_from_layout(*layout);
            if (!dungeon_type.is_empty()) {
                return dungeon_type;
            }
        }
    }

    return "";
}

bool WorldGenerator::is_stone_brick_floor_loot_candidate(int x, int y, int z, int world_seed) {
    setup_biome_rules();
    return get_dungeon_cell(x, y, z, world_seed).top() == id_stone_brick_floor;
}

TileCell WorldGenerator::get_cell(int x, int y, int world_seed) {
    const TileCell base = get_sewer_cell(x, y, 0, world_seed).over(get_base_surface_cell(x, y, world_seed));
    return get_feature_cell(x, y, 0, world_seed).over(base);
}

TileCell WorldGenerator::get_cell(int x, int y, int z, int world_seed) {
    if (z == 0) return get_cell(x, y, world_seed);

    TileCell cell;
    CityStructureContext city_structure = get_city_structure_context(x, y, z);
    if (city_structure.valid && s_db) {
        cell = s_db->get_cell_at(
            city_structure.structure_id,
            city_structure.local_pos.x,
            city_structure.local_pos.y,
            z,
            get_hash(x, y, static_cast<uint32_t>(world_seed))
        );
    } else {
        cell = get_feature_cell(x, y, z, world_seed);
    }
    return cell.ground != 0 ? cell : cell.over(get_base_cell_without_features(x, y, z, world_seed));
}

TileCell WorldGenerator::get_base_cell_without_features(int x, int y, int z, int world_seed) {
    if (z == 0) return get_base_surface_cell(x, y, world_seed);

    TileCell structure;
    uint16_t chunk_id = get_chunk_id_for_cell(x, y);
    ChunkDb* chunk_db = ChunkDb::get_singleton();
    const ChunkInfo* chunk_info = chunk_db ? chunk_db->get_chunk_info(chunk_id) : nullptr;
    if (chunk_info && !chunk_info->structure_type.is_empty() && s_db) {
        const uint32_t packed = get_surface_chunk_data(WorldCoords::chunk_coord(x), WorldCoords::chunk_coord(y));
        const uint8_t rotation = static_cast<uint8_t>(packed >> WorldCoords::ORIENTATION_SHIFT);
        int lx = x % WorldCoords::CHUNK_SIZE; if (lx < 0) lx += WorldCoords::CHUNK_SIZE;
        int ly = y % WorldCoords::CHUNK_SIZE; if (ly < 0) ly += WorldCoords::CHUNK_SIZE;
        int rx = lx, ry = ly;
        const int max_coord = WorldCoords::CHUNK_SIZE - 1;
        switch (rotation) {
            case WorldCoords::ROT_WEST: rx = ly; ry = max_coord - lx; break;
            case WorldCoords::ROT_NORTH: rx = max_coord - lx; ry = max_coord - ly; break;
            case WorldCoords::ROT_EAST: rx = max_coord - ly; ry = lx; break;
        }

        String structure_id = get_structure_id_for_cell(x, y, z, world_seed);
        uint32_t structure_hash = get_hash(x, y, static_cast<uint32_t>(world_seed));
        structure = s_db->get_cell_at(structure_id, rx, ry, z, structure_hash);
        if (structure.ground != 0) return structure;
    }

    const TileCell sewer = get_sewer_cell(x, y, z, world_seed);
    if (!sewer.empty()) return structure.over(sewer);

    const TileCell dungeon = get_dungeon_cell(x, y, z, world_seed);
    if (!dungeon.empty()) return structure.over(dungeon);

    const uint16_t ore = z < 0 && ore_generator ? ore_generator->get_ore_tile(x, y, z, world_seed) : id_void;
    if (ore != id_void) return structure.over({ore});
    const uint16_t natural_host = z == -1 ? id_underground_earth : (z < -1 ? id_solid_rock : id_air);
    return structure.over({natural_host});
}

Dictionary WorldGenerator::get_ore_debug_info(int x, int y, int z, int world_seed) {
    setup_biome_rules();
    if (!ore_generator || z >= 0) {
        Dictionary result;
        result["present"] = false;
        return result;
    }
    Dictionary result = ore_generator->get_debug_info(x, y, z, world_seed);
    if (static_cast<bool>(result.get("present", false))) {
        IdRegistry* registry = IdRegistry::get_singleton();
        const uint16_t final_tile = get_cell(x, y, z, world_seed).top();
        const String final_tile_name = registry ? registry->get_string(final_tile) : String();
        if (final_tile_name != String(result.get("mineral_tile", ""))) {
            result["present"] = false;
            result["blocked_by"] = final_tile_name;
        }
    }
    return result;
}

Array WorldGenerator::get_ore_candidates_for_chunk(int chunk_x, int chunk_y, int world_seed) {
    return ore_generator ? ore_generator->get_candidates_for_chunk(chunk_x, chunk_y, world_seed) : Array();
}

void WorldGenerator::invalidate_cache() {
    regions.clear();
    last_region = nullptr;
    biome_layers.clear();
    city_structure_instances.clear();
    city_structure_by_chunk.clear();
    last_chunk_valid = false;
    water_cache.clear();
    route_cache.clear();
    field_of_chunk.clear();
    sewer_chunk_cache.clear();
    sewer_feature_cache.clear();
    reset_dungeon_cache();
    if (ore_generator) ore_generator->clear_cache();
}

#ifndef SPACETRAVELLER_WORLD_GENERATOR_H
#define SPACETRAVELLER_WORLD_GENERATOR_H

#include <godot_cpp/variant/vector2i.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/string.hpp>
#include <array>
#include <unordered_map>
#include <vector>
#include <cstdint>
#include <memory>
#include "core/world_coords.h"
#include "core/rng.h"
#include "world/dungeon_generator.h"
#include "world/sewer_generator.h"
#include "data/tile_cell.h"
#include "world/overmap/overmap_generator.h"

namespace godot {

struct BiomeTile {
    uint16_t id;
    int weight;
};

struct GroundPatch {
    uint16_t id;
    double level; // patch noise above this grows the patch
    double size;
};

struct BiomeInfo {
    std::vector<BiomeTile> ground_tiles;
    // Grounds that grow in clumps over the main ground (the first tile) instead of single tiles.
    std::vector<GroundPatch> patches;
    int total_weight = 0;
    std::unordered_map<uint16_t, uint16_t> fixed_overrides;
    bool auto_tiled = false;
    uint16_t border_tile_id = 0;
};

struct BiomeLayer {
    int z = 0;
    uint32_t default_chunk_data = 0;
    std::unordered_map<uint64_t, uint32_t> overrides;
};

struct Region {
    std::vector<uint32_t> chunks;
    // The wild land's chunk id under rivers, country paths, farmland and anything built; 0 elsewhere.
    std::vector<uint16_t> land;
};

// The water of one chunk: rivers, sea, lake and wetland pools (overmap::ChannelTile codes), and
// what grows in a wetland's water.
struct ChunkWater {
    std::vector<uint8_t> tiles;
    uint16_t plant = 0;
};

// A country path across one chunk: its centre line in chunk tiles (the first strand) and each
// tile's distance to the nearest strand.
struct RoutePath {
    overmap::Type kind = overmap::Type::NONE;
    std::vector<std::array<double, 2>> line;
    std::vector<float> distance;
};

// How a field is sown: crop rows running one way across the whole field, every period-th row bare.
struct FieldRows {
    const BiomeInfo* crop = nullptr;
    uint16_t gap = 0;
    int period = 0;
    bool along_x = false;
};

// The chunks around a tile, out to two away, that shape its shores, field edges and biome edges.
constexpr int BLUR_CHUNKS = 25;

// The land whose ground a tile shows, and the one whose plants may grow there.
struct LandMix {
    const BiomeInfo* ground = nullptr;
    const BiomeInfo* plants = nullptr;
};

struct DungeonStructureContext {
    bool valid = false;
    String structure_id;
    Vector2i local_pos;
    int local_z = 0;
    Vector3i origin;
};

struct SurfaceFeatureContext {
    bool valid = false;
    String structure_id;
    Vector2i local_pos;
    int local_z = 0;
    Vector3i origin;
};

struct CityStructureContext {
    bool valid = false;
    String structure_id;
    Vector2i local_pos;
    int local_z = 0;
    Vector3i origin;
};

class WorldGenerator {
private:
    std::unique_ptr<class OreGenerator> ore_generator;
    std::unique_ptr<class SewerGenerator> sewer_generator;
    std::unique_ptr<overmap::OvermapGenerator> overmap_generator;
    uint16_t overmap_chunk_ids[static_cast<int>(overmap::Type::COUNT)] = {};
    int world_seed = 0;
    std::unordered_map<uint64_t, Region> regions;
    uint64_t last_region_key = 0;
    const Region* last_region = nullptr;
    int dungeon_reach_chunks = -1;
    std::unordered_map<int, BiomeLayer> biome_layers;
    std::unordered_map<uint16_t, BiomeInfo> biome_rules;
    BiomeInfo alley_gap_tiles;

    // Performance Cache: Last Chunk
    uint64_t last_chunk_key = 0;
    uint16_t last_chunk_id = 0;
    uint8_t last_chunk_rotation = 0;
    uint8_t last_chunk_neighbors = 0;
    const BiomeInfo* last_biome_ptr = nullptr;
    bool last_chunk_valid = false;
    const ChunkWater* last_water = nullptr;
    uint8_t last_crossing_roads = 0;
    bool last_bridge = false;
    bool last_farmland = false;
    bool last_hedgerow = false;
    int8_t last_side_of[BLUR_CHUNKS] = {};
    std::vector<FieldRows> last_sides;
    int8_t last_land_of[BLUR_CHUNKS] = {};
    std::vector<const BiomeInfo*> last_lands;
    const RoutePath* last_route = nullptr;

    // Water drawn tile by tile, one entry per chunk, empty where dry.
    std::unordered_map<uint64_t, ChunkWater> water_cache;
    uint16_t channel_tile_ids[overmap::CHANNEL_STONE + 1] = {};
    uint16_t id_bridge = 0;
    uint16_t id_reeds = 0;
    uint16_t id_mangrove = 0;

    // Each field chunk's field, named by the field's lowest chunk key.
    std::unordered_map<uint64_t, uint64_t> field_of_chunk;
    uint16_t id_hedge = 0;
    uint16_t id_tilled_soil = 0;
    uint16_t id_furrow = 0;

    // Country paths, one entry per path chunk.
    std::unordered_map<uint64_t, RoutePath> route_cache;

    // Data-Driven Registry IDs
    uint16_t id_void = 0;
    uint16_t id_air = 0;
    uint16_t id_building = 0;
    uint16_t id_road = 0;
    uint16_t id_gate = 0;
    uint16_t id_alley = 0;
    uint16_t id_forest = 0;
    uint16_t id_plains = 0;
    uint16_t id_underground_earth = 0;
    uint16_t id_solid_rock = 0;
    uint16_t id_road_bricks = 0;
    uint16_t id_road_flagstone = 0;
    uint16_t id_alley_bricks = 0;
    uint16_t id_alley_flagstone = 0;
    uint16_t id_dirt = 0;
    uint16_t id_crypt_entrance = 0;
    uint16_t id_dungeon = 0;
    uint16_t id_stone_brick_floor = 0;
    uint16_t id_stone_brick_wall = 0;
    uint16_t id_dungeon_door = 0;
    uint16_t id_spider_eggs = 0;
    uint16_t id_stone_brick_wall_web = 0;
    uint16_t id_stone_brick_wall_web_thick = 0;
    uint16_t id_stone_brick_floor_web = 0;
    uint16_t id_stone_brick_floor_web_thick = 0;
    uint16_t tag_road = 0;
    uint16_t tag_open_ground = 0;
    uint16_t tag_water = 0;
    uint16_t tag_still_water = 0;
    uint16_t tag_wetland = 0;
    uint16_t tag_crop = 0;
    uint16_t tag_route = 0;
    uint16_t tag_camp = 0;

    std::unordered_map<uint64_t, SewerChunkDescriptor> sewer_chunk_cache;
    struct SewerFeatureInstance {
        String structure_id;
        Vector2i origin;
        Vector2i source_size;
        Vector2i placed_size;
        uint8_t rotation = WorldCoords::ROT_SOUTH;
    };
    std::unordered_map<uint64_t, std::vector<SewerFeatureInstance>> sewer_feature_cache;

    std::unordered_map<uint64_t, DungeonLayout> dungeon_layout_cache;
    int dungeon_layout_cache_seed = 0;
    bool dungeon_layout_cache_seed_valid = false;
    struct DungeonEntranceRef {
        String dungeon_type;
        Vector2i entrance_chunk;
        int start_z = -1;
    };
    struct SurfaceFeatureInstance {
        bool valid = false;
        bool require_source_chunk = false;
        bool unique = false;
        int chunk_x = 0;
        int chunk_y = 0;
        int index = 0;
        String feature_id;
        Vector2i origin;
        Vector2i source_size;
        Vector2i placed_size;
        uint8_t rotation = WorldCoords::ROT_SOUTH;
    };
    struct CityStructureInstance {
        String structure_id;
        Vector2i origin;
        Vector2i source_size;
        Vector2i placed_size;
        uint8_t rotation = WorldCoords::ROT_SOUTH;
        std::vector<SurfaceFeatureInstance> features;
    };
    std::vector<CityStructureInstance> city_structure_instances;
    std::unordered_map<uint64_t, size_t> city_structure_by_chunk;
    std::vector<DungeonEntranceRef> dungeon_entrance_cache;
    bool dungeon_entrance_cache_valid = false;

    // Pre-fetched singletons/references used during generation
    class StructureDb* s_db = nullptr;
    class IdRegistry* id_reg = nullptr;

    uint32_t get_default_biome_chunk_data(int p_z) const;
    BiomeLayer& get_or_create_biome_layer(int p_z);
    const BiomeLayer* get_biome_layer(int p_z) const;
    const Region& get_region(const Vector2i& p_region_pos);
    overmap::OvermapGenerator& overmap();
    void generate_region(const Vector2i& p_region_pos, Region& r_region);
    void apply_auto_tiling(Region& r_region);
    uint32_t get_surface_chunk_data(int p_chunk_x, int p_chunk_y);
    uint16_t get_surface_land_id(int p_chunk_x, int p_chunk_y);
    const ChunkWater* get_water(int p_chunk_x, int p_chunk_y, uint16_t p_chunk_id);
    void add_shore(int p_chunk_x, int p_chunk_y, bool p_wet, ChunkWater& r_water);
    void add_pools(int p_chunk_x, int p_chunk_y, uint16_t p_chunk_id, ChunkWater& r_water);
    uint8_t road_neighbours(int p_chunk_x, int p_chunk_y);
    TileCell channel_cell(uint8_t p_channel, int p_x, int p_y, int p_local_x, int p_local_y) const;
    bool chunk_has(uint16_t p_chunk_id, uint16_t p_tag) const;
    uint16_t chunk_of(overmap::Type p_type) const { return overmap_chunk_ids[static_cast<int>(p_type)]; }
    uint64_t field_label(int p_chunk_x, int p_chunk_y, uint16_t p_chunk_id);
    FieldRows field_rows(int p_chunk_x, int p_chunk_y, uint16_t p_chunk_id);
    void setup_farmland(int p_chunk_x, int p_chunk_y);
    TileCell crop_cell(const FieldRows& p_rows, int p_x, int p_y);
    TileCell farm_cell(int p_x, int p_y, int p_local_x, int p_local_y);
    TileCell hedge_bank_cell(int p_x, int p_y);
    uint16_t get_ground_id(int p_chunk_x, int p_chunk_y);
    void setup_lands(int p_chunk_x, int p_chunk_y);
    LandMix land_at(int p_x, int p_y) const;
    TileCell land_cell(int p_x, int p_y);
    TileCell clear_land_cell(int p_x, int p_y);
    overmap::Type route_kind(uint16_t p_chunk_id) const;
    double route_crossing(int p_chunk_x, int p_chunk_y, int p_side);
    double gate_crossing(int p_chunk_x, int p_chunk_y, int p_side);
    const RoutePath& route_path(int p_chunk_x, int p_chunk_y);
    TileCell route_cell(int p_x, int p_y, int p_local_x, int p_local_y);
    int get_dungeon_reach_chunks();
    const std::vector<DungeonEntranceRef>& get_dungeon_entrances_near(int x, int y);
    void set_biome_chunk_data(int p_chunk_x, int p_chunk_y, int p_z, uint32_t p_data);
    void stamp_dungeon_layout_biomes(const DungeonLayout& p_layout);
    TileCell get_base_surface_cell(int x, int y, int world_seed);
    TileCell structure_on_land(const String& p_structure_id, TileCell p_cell, int p_x, int p_y);
    TileCell get_natural_cell(int x, int y);
    TileCell get_alley_surface_cell(int p_local_x, int p_local_y, int p_world_x, int p_world_y, int p_world_seed);
    bool alley_garden_strip_has_building_entrance(
        int p_local_x,
        int p_local_y,
        int p_world_x,
        int p_world_y,
        WorldCoords::NeighborBits p_side,
        int p_world_seed
    );
    TileCell get_feature_cell(int x, int y, int z, int world_seed);
    const CityStructureInstance* city_structure_at(int p_chunk_x, int p_chunk_y);
    std::vector<SurfaceFeatureInstance> place_structure_features(const CityStructureInstance& p_owner) const;
    bool find_feature_at(int x, int y, int z, int world_seed, SurfaceFeatureInstance& r_instance, bool p_include_void_tiles = false);
    TileCell get_base_cell_without_features(int x, int y, int z, int world_seed);
    TileCell get_dungeon_cell(int x, int y, int z, int world_seed);
    TileCell get_dungeon_layout_cell(const DungeonLayout& p_layout, int x, int y, bool p_include_dynamic) const;
    DungeonLayout* get_or_create_dungeon_layout(const String& p_dungeon_type, const Vector2i& p_entrance_chunk, int p_world_seed);
    void try_place_dynamic_dungeon_features(DungeonLayout& r_layout, const DungeonInfo& p_info, int p_world_seed);
    bool try_place_spider_nest(
        DungeonLayout& r_layout,
        int p_world_seed,
        const Vector2i& p_center,
        int p_radius_min,
        int p_radius_max,
        int p_egg_count_min,
        int p_egg_count_max,
        uint64_t p_salt,
        int& r_placed_radius
    );
    void reset_dungeon_cache();
    void add_region_sewers(const Vector2i& p_region_pos, const Region& p_region);
    const SewerChunkDescriptor* get_sewer_chunk_descriptor(int p_chunk_x, int p_chunk_y, int p_world_seed);
    const SewerFeatureInstance* get_sewer_feature_instance(int x, int y, int z, int world_seed);
    TileCell get_sewer_cell(int x, int y, int z, int world_seed);
    void rebuild_dungeon_entrance_cache();
    bool validate_surface_feature_anchor(
        const String& p_feature_id,
        const Vector2i& p_origin,
        const Vector2i& p_source_size,
        const Vector2i& p_placed_size,
        uint8_t p_rotation,
        int p_world_seed,
        bool p_require_source_chunk,
        int p_source_chunk_x,
        int p_source_chunk_y
    );
    TileCell get_surface_feature_cell_at(
        const String& p_feature_id,
        int p_local_x,
        int p_local_y,
        const Vector2i& p_source_size,
        uint8_t p_rotation,
        uint32_t p_position_hash = 0,
        int p_z = 0
    ) const;

public:
    WorldGenerator();
    ~WorldGenerator();

    void setup_biome_rules();
    void set_world_seed(int p_world_seed);
    const std::vector<overmap::Site>& get_sites() { return overmap().sites(); }
    Dictionary get_region_chunk_ids(const Vector2i& p_region_pos);
    // Packed chunk data of one region, row by row.
    PackedInt32Array get_region_chunks(const Vector2i& p_region_pos);
    // Every region built so far.
    Array get_built_regions() const;
    // The whole world at coarse resolution, with its roads and settlements.
    Dictionary get_world_map();
    // The chunk in the middle of the city where a new game starts.
    Vector2i get_start_chunk();
    TileCell get_cell(int x, int y, int world_seed);
    TileCell get_cell(int x, int y, int z, int world_seed);
    uint32_t get_biome_chunk_data(int p_chunk_x, int p_chunk_y, int p_z, int p_world_seed);
    uint16_t get_biome_id_for_chunk(int p_chunk_x, int p_chunk_y, int p_z, int p_world_seed);
    uint16_t get_biome_id_for_cell(int x, int y, int z, int world_seed);
    uint16_t get_chunk_id_for_cell(int x, int y);
    // City roads and alleys, not the country roads between cities.
    bool is_city_street(int x, int y);
    uint8_t get_chunk_rotation_for_cell(int x, int y);
    String get_structure_id_for_chunk(uint16_t p_chunk_id) const;
    String get_structure_id_for_cell(int x, int y, int world_seed);
    String get_structure_id_for_cell(int x, int y, int z, int world_seed);
    DungeonStructureContext get_dungeon_structure_context(int x, int y, int z, int world_seed);
    SurfaceFeatureContext get_surface_feature_context(int x, int y, int z, int world_seed);
    CityStructureContext get_city_structure_context(int x, int y, int z);
    String get_dungeon_type_for_cell(int x, int y, int z, int world_seed);
    bool is_stone_brick_floor_loot_candidate(int x, int y, int z, int world_seed);
    Dictionary get_ore_debug_info(int x, int y, int z, int world_seed);
    Array get_ore_candidates_for_chunk(int chunk_x, int chunk_y, int world_seed);

    uint16_t pick_weighted_tile(const BiomeInfo& info, uint32_t hash);
    TileCell pick_weighted_cell(const BiomeInfo& info, uint32_t hash);
    uint16_t ground_tile(const BiomeInfo& info, int x, int y) const;
    bool is_ground(const BiomeInfo& p_land, uint16_t p_tile) const;
    
    uint32_t get_hash(int x, int y, uint32_t seed) const {
        return static_cast<uint32_t>(Rng::hash_pos(seed, Vector2i(x, y), Rng::BIOME) >> 32);
    }

    void invalidate_cache();
};

}

#endif // SPACETRAVELLER_WORLD_GENERATOR_H

#ifndef SPACETRAVELLER_OVERMAP_TYPES_H
#define SPACETRAVELLER_OVERMAP_TYPES_H

#include <cstdint>

namespace overmap {

// Water and wetland types come first, then wild land from BEACH to SNOWFIELD, then what people built,
// then wild sites and camps.
enum class Type : uint8_t {
    NONE,
    OCEAN,
    LAKE,
    RIVER,
    STREAM,
    RAPIDS,
    WATERFALL,
    SPRING,
    FORD,
    ESTUARY,
    OXBOW_LAKE,
    MARSH,
    SALT_MARSH,
    MANGROVE,
    MUDFLAT,
    BEACH,
    FOREST,
    MIXED_FOREST,
    CONIFER_FOREST,
    JUNGLE,
    BAMBOO_FOREST,
    DRY_FOREST,
    PLAINS,
    DRY_GRASSLAND,
    SCRUB,
    SAVANNA,
    HEATH,
    BOG,
    DESERT,
    DUNES,
    TUNDRA,
    BARE_ROCK,
    SNOWFIELD,
    STONE_ROAD,
    DIRT_ROAD,
    TRAIL,
    BRIDGE,
    ROAD,
    ALLEY,
    WALL,
    GATE,
    PALACE,
    PLAZA,
    BUILDING,
    NOBLE_HOUSE,
    COTTAGE,
    FOOD_MARKET,
    EQUIPMENT_MARKET,
    MARKET_HALL,
    SMITHY,
    PARK,
    TAVERN,
    ADVENTURER_GUILD,
    CHURCH,
    GRAVEYARD,
    WHEAT_FIELD,
    BARLEY_FIELD,
    PLOUGHED_FIELD,
    HEDGEROW,
    BARN,
    FARMHOUSE,
    BANDIT_CAMP,
    CRYPT_ENTRANCE,
    SPIDER_CAVE_ENTRANCE,
    GOBLIN_CAVE_ENTRANCE,
    BEAR_CAVE_ENTRANCE,
    MINE_ENTRANCE,
    BOSS_HALL,
    SHACK,
    LOOT_STORE,
    PRISON_CAGE,
    WATCHTOWER,
    FALLEN_WALL,
    CHIEF_HALL,
    LONGHOUSE,
    EARTH_BANK,
    STANDING_STONE,
    FAMILY_TENT,
    STORE_TENT,
    WELL,
    JUNGLE_HUT,
    GARDEN_PATCH,
    STONE_SHRINE,
    ANIMAL_PEN,
    FENCE,
    TRODDEN_GRASS,
    LOG_WALL,
    TRAMPLED_EARTH,
    CAMPFIRE,
    COUNT,
};

// The game chunk each overmap type becomes (data/chunks/chunks.json).
inline const char* chunk_id(Type p_type) {
    static const char* ids[] = {
        "void", "ocean", "lake", "river", "stream", "rapids", "waterfall", "spring", "ford", "estuary",
        "oxbow_lake", "marsh", "salt_marsh", "mangrove", "mudflat", "beach", "forest", "mixed_forest",
        "conifer_forest", "jungle", "bamboo_forest", "dry_forest", "plains", "dry_grassland", "scrub",
        "savanna", "heath", "bog", "desert", "dunes", "tundra", "bare_rock", "snowfield", "stone_road",
        "dirt_road", "trail", "bridge", "road", "alley", "wall", "gate", "palace", "plaza", "building",
        "noble_house", "cottage", "food_market", "equipment_market", "market_hall", "smithy", "park",
        "tavern", "adventurer_guild", "church", "graveyard", "wheat_field", "barley_field",
        "ploughed_field", "hedgerow", "barn", "farmhouse",
        "bandit_camp", "crypt_entrance", "spider_cave_entrance", "goblin_cave_entrance", "bear_cave_entrance",
        "mine_entrance", "boss_hall", "shack", "loot_store", "prison_cage", "watchtower", "fallen_wall",
        "chief_hall", "longhouse", "earth_bank", "standing_stone", "family_tent", "store_tent", "well",
        "jungle_hut", "garden_patch", "stone_shrine", "animal_pen", "fence", "trodden_grass", "log_wall",
        "trampled_earth", "campfire",
    };
    static_assert(sizeof(ids) / sizeof(ids[0]) == static_cast<int>(Type::COUNT));
    return ids[static_cast<int>(p_type)];
}

inline bool is_wild_land(Type p_type) {
    return p_type >= Type::BEACH && p_type <= Type::SNOWFIELD;
}

// A plot a building stands on.
inline bool is_lot(Type p_type) {
    return (p_type >= Type::BUILDING && p_type <= Type::GRAVEYARD) || p_type == Type::BARN || p_type == Type::FARMHOUSE;
}

// Part of a bandit or barbarian camp.
inline bool is_camp(Type p_type) {
    return p_type == Type::BANDIT_CAMP || (p_type >= Type::BOSS_HALL && p_type <= Type::CAMPFIRE);
}

// What the front of a building can face: a road, street, lane or town wall.
inline bool is_frontage(Type p_type) {
    return (p_type >= Type::STONE_ROAD && p_type <= Type::GATE) || p_type == Type::PLAZA;
}

}

#endif

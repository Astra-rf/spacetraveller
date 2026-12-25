#ifndef SPACETRAVELLER_STRUCTURE_DB_H
#define SPACETRAVELLER_STRUCTURE_DB_H

#include <godot_cpp/classes/object.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/vector2i.hpp>
#include "database.h"
#include "feature_db.h"
#include "tile_cell.h"
#include <vector>
#include <unordered_map>

namespace godot {

enum DungeonRoomEntranceMask : uint8_t {
    DUNGEON_ROOM_ENTRANCE_NORTH = 1 << 0,
    DUNGEON_ROOM_ENTRANCE_SOUTH = 1 << 1,
    DUNGEON_ROOM_ENTRANCE_EAST = 1 << 2,
    DUNGEON_ROOM_ENTRANCE_WEST = 1 << 3,
    DUNGEON_ROOM_ENTRANCE_ALL = DUNGEON_ROOM_ENTRANCE_NORTH |
        DUNGEON_ROOM_ENTRANCE_SOUTH |
        DUNGEON_ROOM_ENTRANCE_EAST |
        DUNGEON_ROOM_ENTRANCE_WEST
};

enum class RuleType : uint8_t {
    SPAWN_ENTITY,
    SPAWN_ENTITY_GROUP,
    SPAWN_LOOT_TABLE,
    SPAWN_ITEM,
    SET_METADATA,
    POINT_OF_INTEREST
};

struct StructureRuleInfo {
    RuleType type = RuleType::SPAWN_ENTITY;
    Vector2i pos;
    String entity;
    String entity_group;
    String job;
    String dialogue_id;
    String faction;
    String reaction_policy;
    String downed_target_policy;
    int reaction_radius = 0;
    String ai_state;
    Array extra_roles; // Added to the roles of the job
    uint16_t loot_table = 0;
    uint16_t item_id = 0;
    int amount = 0;
    std::vector<String> poi_tags;
    std::vector<String> poi_allowed_roles;
    int poi_dwell_min = 0;
    int poi_dwell_max = 0;
    int poi_weight = 0;
    bool poi_initial_visitor_spawn = false;
    Dictionary params;
};

// One square of a level's ground or objects: a tile, or a group to pick one from.
struct StructureTile {
    uint16_t tile = 0;
    uint16_t tile_group = 0;
};

struct StructureLevelInfo {
    std::vector<StructureTile> ground;
    std::vector<StructureTile> objects; // Empty where the level has none
    String blueprint;
    String object_blueprint;
    Array palette;
    Array rule_groups;
    std::vector<StructureRuleInfo> rules;
    Vector2i size = Vector2i(24, 24);
};

struct StructureInfo {
    std::vector<StructureRuleInfo> rules;
    std::unordered_map<int, StructureLevelInfo> levels;
    String type = "";
    Vector2i size = Vector2i(24, 24);
    std::vector<uint8_t> placement_rotations;
    std::vector<FeatureSpawnInfo> feature_spawns;
    String style; // Structures of one type and style share a single chance of being picked
    String loot_set; // What its furniture holds, where not the usual
    bool wild = false; // Trees keep growing where the structure leaves the land free
    std::vector<int> entrances;
    uint8_t dungeon_room_entrance_mask = DUNGEON_ROOM_ENTRANCE_ALL;
};

class StructureDb : public Object, public DataBase<StructureInfo, StructureDb> {
    GDCLASS(StructureDb, Object)

private:
    static const int CHUNK_SIZE;
    std::unordered_map<String, std::vector<String>, StringHasher> structures_by_type;
    std::unordered_map<String, std::vector<std::vector<String>>, StringHasher> styles_by_type;

protected:
    static void _bind_methods();
    virtual StructureInfo _parse_row(const Dictionary &p_data) override;

public:
    StructureDb();
    ~StructureDb();

    void initialize_data();
    Array get_ids() const { return DataBase::get_ids(); }

    Dictionary get_levels(const String &p_id) const;
    String get_structure_type(const String &p_id) const;
    Array get_structure_types() const;
    Array get_dungeon_room_entrances(const String& p_structure_id) const;

    // Fast C++ access
    const StructureInfo* get_structure_info(const String &p_id) const;
    const std::vector<String>* get_structure_ids_by_type(const String& p_type) const;
    String pick_structure_of_type(const String& p_type, uint64_t p_hash) const;
    uint8_t get_dungeon_room_entrance_mask(const String& p_structure_id) const;
    Vector2i get_structure_size(const String &p_structure_id) const;
    TileCell get_cell_at(const String &p_structure_id, int p_x, int p_y, int p_z, uint32_t p_position_hash = 0) const;
};

}

#endif // ! SPACETRAVELLER_STRUCTURE_DB_H

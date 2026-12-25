#include "structure_db.h"
#include "tile_group_db.h"
#include "core/id_registry.h"
#include "core/world_coords.h"
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/utility_functions.hpp>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace godot {

template<> StructureDb* DataBase<StructureInfo, StructureDb>::singleton = nullptr;
const int StructureDb::CHUNK_SIZE = WorldCoords::CHUNK_SIZE;
static constexpr int64_t MAX_STRUCTURE_CELLS = 1024 * 1024;

static bool is_valid_structure_size(const Vector2i& p_size) {
    const int64_t total = static_cast<int64_t>(p_size.x) * static_cast<int64_t>(p_size.y);
    return p_size.x > 0 && p_size.y > 0 && total <= MAX_STRUCTURE_CELLS;
}

static std::vector<uint8_t> parse_placement_rotations(const Dictionary& p_data, const String& p_structure_id) {
    std::vector<uint8_t> rotations;
    Variant placement_var = p_data.get("placement", Variant());
    if (placement_var.get_type() == Variant::DICTIONARY) {
        Dictionary placement = placement_var;
        Variant rotations_var = placement.get("rotations", Variant());
        if (rotations_var.get_type() == Variant::ARRAY) {
            Array values = rotations_var;
            for (int i = 0; i < values.size(); i++) {
                const int rotation = static_cast<int>(values[i]);
                if (rotation < 0 || rotation > 3) {
                    UtilityFunctions::push_error("[StructureDb] Invalid placement rotation in structure ", p_structure_id, ".");
                    continue;
                }
                const uint8_t value = static_cast<uint8_t>(rotation);
                if (std::find(rotations.begin(), rotations.end(), value) == rotations.end()) {
                    rotations.push_back(value);
                }
            }
        }
    }
    if (rotations.empty()) {
        rotations = { WorldCoords::ROT_SOUTH, WorldCoords::ROT_WEST, WorldCoords::ROT_NORTH, WorldCoords::ROT_EAST };
    }
    return rotations;
}

static bool parse_rule_type(const String& p_type, RuleType& r_type) {
    if (p_type == "spawn_entity") {
        r_type = RuleType::SPAWN_ENTITY;
        return true;
    }
    if (p_type == "spawn_entity_group") {
        r_type = RuleType::SPAWN_ENTITY_GROUP;
        return true;
    }
    if (p_type == "spawn_loot_table") {
        r_type = RuleType::SPAWN_LOOT_TABLE;
        return true;
    }
    if (p_type == "spawn_item") {
        r_type = RuleType::SPAWN_ITEM;
        return true;
    }
    if (p_type == "set_metadata") {
        r_type = RuleType::SET_METADATA;
        return true;
    }
    if (p_type == "point_of_interest") {
        r_type = RuleType::POINT_OF_INTEREST;
        return true;
    }
    return false;
}

static bool is_valid_poi_identifier(const String& p_value) {
    if (p_value.is_empty() || p_value != p_value.to_lower()) return false;
    for (int i = 0; i < p_value.length(); i++) {
        const char32_t c = p_value[i];
        if (!((c >= U'a' && c <= U'z') || (c >= U'0' && c <= U'9') || c == U'_')) {
            return false;
        }
    }
    return true;
}

static bool parse_poi_identifier_list(
    const Variant& p_value,
    const String& p_field,
    const String& p_structure_id,
    int p_rule_index,
    std::vector<String>& r_values
) {
    if (p_value.get_type() != Variant::ARRAY) {
        UtilityFunctions::push_error(
            "[StructureDb] POI rule ", p_rule_index, " in structure ", p_structure_id,
            " requires a non-empty '", p_field, "' array."
        );
        return false;
    }
    Array values = p_value;
    if (values.is_empty()) {
        UtilityFunctions::push_error(
            "[StructureDb] POI rule ", p_rule_index, " in structure ", p_structure_id,
            " requires a non-empty '", p_field, "' array."
        );
        return false;
    }
    for (int i = 0; i < values.size(); i++) {
        if (values[i].get_type() != Variant::STRING) {
            UtilityFunctions::push_error(
                "[StructureDb] POI rule ", p_rule_index, " in structure ", p_structure_id,
                " has a non-string '", p_field, "' value."
            );
            return false;
        }
        const String value = String(values[i]);
        if (!is_valid_poi_identifier(value)) {
            UtilityFunctions::push_error(
                "[StructureDb] POI rule ", p_rule_index, " in structure ", p_structure_id,
                " has invalid '", p_field, "' value: ", value
            );
            return false;
        }
        if (std::find(r_values.begin(), r_values.end(), value) == r_values.end()) {
            r_values.push_back(value);
        }
    }
    return true;
}

static bool variant_to_rule_coordinate(const Variant& p_value, int& r_coordinate);

static bool parse_poi_dwell(
    const Variant& p_value,
    const String& p_structure_id,
    int p_rule_index,
    int& r_min,
    int& r_max
) {
    if (p_value.get_type() != Variant::ARRAY) {
        UtilityFunctions::push_error(
            "[StructureDb] POI rule ", p_rule_index, " in structure ", p_structure_id,
            " requires 'dwell_turns' as [minimum, maximum]."
        );
        return false;
    }
    Array dwell = p_value;
    if (dwell.size() != 2
        || !variant_to_rule_coordinate(dwell[0], r_min)
        || !variant_to_rule_coordinate(dwell[1], r_max)) {
        UtilityFunctions::push_error(
            "[StructureDb] POI rule ", p_rule_index, " in structure ", p_structure_id,
            " requires two integer 'dwell_turns' values."
        );
        return false;
    }
    if (r_min <= 0 || r_max < r_min) {
        UtilityFunctions::push_error(
            "[StructureDb] POI rule ", p_rule_index, " in structure ", p_structure_id,
            " has invalid 'dwell_turns'; require 0 < minimum <= maximum."
        );
        return false;
    }
    return true;
}

static bool parse_poi_weight(
    const Variant& p_value,
    const String& p_structure_id,
    int p_rule_index,
    int& r_weight
) {
    if (!variant_to_rule_coordinate(p_value, r_weight) || r_weight <= 0) {
        UtilityFunctions::push_error(
            "[StructureDb] POI rule ", p_rule_index, " in structure ", p_structure_id,
            " requires a positive integer 'weight'."
        );
        return false;
    }
    return true;
}

static int variant_to_level(const Variant& p_value, int p_default = 0) {
    if (p_value.get_type() == Variant::STRING) {
        return String(p_value).to_int();
    }
    return static_cast<int>(p_value);
}

static bool parse_dungeon_room_side(const String& p_side, uint8_t& r_mask) {
    if (p_side == "north" || p_side == "n") {
        r_mask |= DUNGEON_ROOM_ENTRANCE_NORTH;
        return true;
    }
    if (p_side == "south" || p_side == "s") {
        r_mask |= DUNGEON_ROOM_ENTRANCE_SOUTH;
        return true;
    }
    if (p_side == "east" || p_side == "e") {
        r_mask |= DUNGEON_ROOM_ENTRANCE_EAST;
        return true;
    }
    if (p_side == "west" || p_side == "w") {
        r_mask |= DUNGEON_ROOM_ENTRANCE_WEST;
        return true;
    }
    if (p_side == "all") {
        r_mask |= DUNGEON_ROOM_ENTRANCE_ALL;
        return true;
    }
    return false;
}

static uint8_t parse_dungeon_room_entrance_mask(const Dictionary& p_data, const String& p_structure_id) {
    if (!p_data.has("dungeon_room")) {
        return DUNGEON_ROOM_ENTRANCE_ALL;
    }

    Variant room_var = p_data["dungeon_room"];
    if (room_var.get_type() != Variant::DICTIONARY) {
        UtilityFunctions::push_error("[StructureDb] dungeon_room must be a dictionary in structure ", p_structure_id);
        return DUNGEON_ROOM_ENTRANCE_ALL;
    }

    Dictionary room_data = room_var;
    Variant entrances_var = room_data.get("entrances", Variant());
    if (entrances_var.get_type() != Variant::ARRAY) {
        return DUNGEON_ROOM_ENTRANCE_ALL;
    }

    Array entrances = entrances_var;
    uint8_t mask = 0;
    for (int i = 0; i < entrances.size(); i++) {
        String side = String(entrances[i]).to_lower();
        if (!parse_dungeon_room_side(side, mask)) {
            UtilityFunctions::push_error("[StructureDb] Unknown dungeon room entrance side in structure ", p_structure_id, ": ", side);
        }
    }

    return mask;
}

static std::vector<int> parse_structure_entrances(const Dictionary& p_data, const String& p_structure_id) {
    std::vector<int> entrances;
    Variant entrance_var = p_data.get("entrance", Variant());
    if (entrance_var.get_type() == Variant::NIL) {
        return entrances;
    }
    if (entrance_var.get_type() != Variant::ARRAY) {
        UtilityFunctions::push_error("[StructureDb] entrance must be an array in structure ", p_structure_id);
        return entrances;
    }

    Array entrance_array = entrance_var;
    entrances.reserve(entrance_array.size());
    for (int i = 0; i < entrance_array.size(); i++) {
        entrances.push_back(static_cast<int>(entrance_array[i]));
    }
    return entrances;
}

static bool variant_to_rule_coordinate(const Variant& p_value, int& r_coordinate) {
    int64_t value = 0;
    if (p_value.get_type() == Variant::INT) {
        value = static_cast<int64_t>(p_value);
    } else if (p_value.get_type() == Variant::FLOAT) {
        const double float_value = static_cast<double>(p_value);
        if (!std::isfinite(float_value) || std::floor(float_value) != float_value) {
            return false;
        }
        if (float_value < static_cast<double>(std::numeric_limits<int>::min())
            || float_value > static_cast<double>(std::numeric_limits<int>::max())) {
            return false;
        }
        value = static_cast<int64_t>(float_value);
    } else {
        return false;
    }

    if (value < std::numeric_limits<int>::min() || value > std::numeric_limits<int>::max()) {
        return false;
    }
    r_coordinate = static_cast<int>(value);
    return true;
}

static bool variant_to_rule_position(const Variant& p_value, Vector2i& r_position) {
    if (p_value.get_type() != Variant::ARRAY) {
        return false;
    }
    Array position_data = p_value;
    if (position_data.size() != 2) {
        return false;
    }

    int x = 0;
    int y = 0;
    if (!variant_to_rule_coordinate(position_data[0], x)
        || !variant_to_rule_coordinate(position_data[1], y)) {
        return false;
    }
    r_position = Vector2i(x, y);
    return true;
}

static void parse_rules(
    const Array& p_rules,
    const String& p_structure_id,
    StructureLevelInfo& r_level,
    IdRegistry* p_id_reg,
    const Vector2i& p_size
) {
    for (int i = 0; i < p_rules.size(); i++) {
        if (p_rules[i].get_type() != Variant::DICTIONARY) continue;
        Dictionary rule_data = p_rules[i];

        if (rule_data.has("pos")) {
            UtilityFunctions::push_error(
                "[StructureDb] Rule ", i, " in structure ", p_structure_id,
                " uses removed 'pos'; use a non-empty 'positions' array."
            );
            continue;
        }

        Variant positions_var = rule_data.get("positions", Variant());
        if (positions_var.get_type() != Variant::ARRAY) {
            UtilityFunctions::push_error(
                "[StructureDb] Rule ", i, " in structure ", p_structure_id,
                " is missing a valid 'positions' array."
            );
            continue;
        }
        Array positions_data = positions_var;
        if (positions_data.is_empty()) {
            UtilityFunctions::push_error(
                "[StructureDb] Rule ", i, " in structure ", p_structure_id,
                " has an empty 'positions' array."
            );
            continue;
        }

        StructureRuleInfo rule;
        rule.entity = String(rule_data.get("entity", rule_data.get("race_id", "")));
        rule.entity_group = String(rule_data.get("entity_group", rule_data.get("entity_group_id", "")));
        rule.job = String(rule_data.get("job", ""));
        rule.dialogue_id = String(rule_data.get("dialogue_id", ""));
        rule.faction = String(rule_data.get("faction", ""));
        rule.reaction_policy = String(rule_data.get("reaction_policy", ""));
        Dictionary attack_policy =
            rule_data.get("attack_policy", Dictionary());
        rule.downed_target_policy = String(
            attack_policy.get("downed_targets", "")).to_lower();
        rule.reaction_radius = static_cast<int>(rule_data.get("reaction_radius", 0));
        rule.ai_state = String(rule_data.get("ai_state", ""));
        rule.extra_roles = rule_data.get("extra_roles", Array());

        String type_str = String(rule_data.get("type", ""));
        if (!parse_rule_type(type_str, rule.type)) {
            UtilityFunctions::push_error("[StructureDb] Unknown rule type in structure ", p_structure_id, ": ", type_str);
            continue;
        }

        if (rule.type == RuleType::POINT_OF_INTEREST) {
            if (!parse_poi_identifier_list(
                    rule_data.get("tags", Variant()), "tags", p_structure_id, i, rule.poi_tags)
                || !parse_poi_identifier_list(
                    rule_data.get("allowed_roles", Variant()), "allowed_roles", p_structure_id, i, rule.poi_allowed_roles)
                || !parse_poi_dwell(
                    rule_data.get("dwell_turns", Variant()), p_structure_id, i,
                    rule.poi_dwell_min, rule.poi_dwell_max)
                || !parse_poi_weight(
                    rule_data.get("weight", Variant()), p_structure_id, i,
                    rule.poi_weight)) {
                continue;
            }
            rule.poi_initial_visitor_spawn =
                static_cast<bool>(rule_data.get("initial_visitor_spawn", false));
        }

        String loot_table = String(rule_data.get("loot_table", ""));
        if (p_id_reg && !loot_table.is_empty()) {
            rule.loot_table = p_id_reg->register_string(loot_table);
        }

        String item_id_str = String(rule_data.get("item_id", ""));
        if (p_id_reg && !item_id_str.is_empty()) {
            rule.item_id = p_id_reg->register_string(item_id_str);
        }
        rule.amount = static_cast<int>(rule_data.get("amount", Variant(0)));

        std::vector<Vector2i> positions;
        positions.reserve(positions_data.size());
        bool positions_valid = true;
        for (int position_index = 0; position_index < positions_data.size(); position_index++) {
            Vector2i position;
            if (!variant_to_rule_position(positions_data[position_index], position)) {
                UtilityFunctions::push_error(
                    "[StructureDb] Rule ", i, " in structure ", p_structure_id,
                    " has invalid position at index ", position_index, "."
                );
                positions_valid = false;
                break;
            }
            if (position.x < 0 || position.x >= p_size.x || position.y < 0 || position.y >= p_size.y) {
                UtilityFunctions::push_error(
                    "[StructureDb] Rule ", i, " in structure ", p_structure_id,
                    " has out-of-bounds position: ", position
                );
                positions_valid = false;
                break;
            }
            if (rule.type == RuleType::POINT_OF_INTEREST
                && std::find(positions.begin(), positions.end(), position) != positions.end()) {
                UtilityFunctions::push_error(
                    "[StructureDb] POI rule ", i, " in structure ", p_structure_id,
                    " contains duplicate position: ", position
                );
                positions_valid = false;
                break;
            }
            positions.push_back(position);
        }
        if (!positions_valid) {
            continue;
        }

        r_level.rule_groups.push_back(rule_data.duplicate(true));
        for (const Vector2i& position : positions) {
            StructureRuleInfo positioned_rule = rule;
            positioned_rule.pos = position;
            positioned_rule.params = rule_data.duplicate(true);
            positioned_rule.params.erase("positions");
            Array position_data;
            position_data.push_back(position.x);
            position_data.push_back(position.y);
            positioned_rule.params["pos"] = position_data;
            r_level.rules.push_back(std::move(positioned_rule));
        }
    }
}

static bool parse_blueprint(
    const String& p_blueprint,
    const std::vector<StructureTile>& p_palette,
    const Vector2i& p_size,
    const String& p_structure_id,
    std::vector<StructureTile>& r_tiles
) {
    const int total_tiles = p_size.x * p_size.y;
    r_tiles.reserve(total_tiles);
    const String rle = p_blueprint.replace("(", "").replace(")", "").replace("[", "").replace("]", "");
    const PackedStringArray parts = rle.split(",");
    for (int i = 0; i < parts.size(); i++) {
        const String part = parts[i].strip_edges();
        if (part.is_empty()) continue;

        const PackedStringArray sub = part.split("x");
        if (sub.size() != 2 || !sub[0].is_valid_int() || !sub[1].is_valid_int()) {
            UtilityFunctions::push_error("[StructureDb] Malformed RLE in ", p_structure_id, ": ", part);
            return false;
        }

        const int count = sub[0].to_int();
        const int palette_idx = sub[1].to_int();
        if (count <= 0 || palette_idx < 0 || palette_idx >= static_cast<int>(p_palette.size()) || count > total_tiles - static_cast<int>(r_tiles.size())) {
            UtilityFunctions::push_error("[StructureDb] Invalid RLE run in ", p_structure_id, ": ", part);
            return false;
        }
        r_tiles.insert(r_tiles.end(), count, p_palette[palette_idx]);
    }
    if (static_cast<int>(r_tiles.size()) != total_tiles) {
        UtilityFunctions::push_error("[StructureDb] RLE cell count does not match size for ", p_structure_id, ".");
        return false;
    }
    return true;
}

static StructureLevelInfo parse_level(
    const Dictionary& p_data,
    const String& p_structure_id,
    IdRegistry* p_id_reg,
    const Vector2i& p_size
) {
    StructureLevelInfo level;
    level.blueprint = p_data.get("blueprint", "");
    level.object_blueprint = p_data.get("objects", "");
    level.palette = p_data.get("palette", Array());
    level.size = p_size;
    parse_rules(p_data.get("rules", Array()), p_structure_id, level, p_id_reg, p_size);

    std::vector<StructureTile> tiles;
    TileGroupDb* tile_group_db = TileGroupDb::get_singleton();
    for (int i = 0; i < level.palette.size(); i++) {
        StructureTile tile;
        if (level.palette[i].get_type() == Variant::DICTIONARY) {
            const Dictionary entry = level.palette[i];
            const String tile_str = entry.get("tile", "");
            const String tile_group_str = entry.get("tile_group", "");
            if (!tile_group_str.is_empty() && p_id_reg) {
                tile.tile_group = p_id_reg->register_string(tile_group_str);
                const TileGroupInfo* group = tile_group_db ? tile_group_db->get_tile_group(tile_group_str) : nullptr;
                if (group && !group->entries.empty()) tile.tile = group->entries[0].tile_id;
            } else if (!tile_str.is_empty() && p_id_reg) {
                tile.tile = p_id_reg->register_string(tile_str);
            }
        } else if (p_id_reg) {
            tile.tile = p_id_reg->register_string(level.palette[i]);
        }
        tiles.push_back(tile);
    }

    if (!parse_blueprint(level.blueprint, tiles, p_size, p_structure_id, level.ground)) return StructureLevelInfo();
    if (!level.object_blueprint.is_empty() && !parse_blueprint(level.object_blueprint, tiles, p_size, p_structure_id, level.objects)) {
        return StructureLevelInfo();
    }
    return level;
}

void StructureDb::_bind_methods() {
    ClassDB::bind_static_method("StructureDb", D_METHOD("get_singleton"), &StructureDb::get_singleton);
    ClassDB::bind_method(D_METHOD("initialize_data"), &StructureDb::initialize_data);
    ClassDB::bind_method(D_METHOD("get_ids"), &StructureDb::get_ids);
    ClassDB::bind_method(D_METHOD("get_levels", "id"), &StructureDb::get_levels);
    ClassDB::bind_method(D_METHOD("get_structure_size", "id"), &StructureDb::get_structure_size);
    ClassDB::bind_method(D_METHOD("get_structure_type", "id"), &StructureDb::get_structure_type);
    ClassDB::bind_method(D_METHOD("get_structure_types"), &StructureDb::get_structure_types);
    ClassDB::bind_method(D_METHOD("get_dungeon_room_entrances", "id"), &StructureDb::get_dungeon_room_entrances);
}

StructureDb::StructureDb() {}
StructureDb::~StructureDb() {}

void StructureDb::initialize_data() {
    structures_by_type.clear();
    styles_by_type.clear();
    DataBase::initialize_data("res://data/structures");

    for (const auto& pair : cache) {
        const StructureInfo& info = pair.second;
        if (info.type.is_empty()) continue;
        structures_by_type[info.type].push_back(pair.first);
    }

    for (auto& pair : structures_by_type) {
        std::sort(pair.second.begin(), pair.second.end());

        std::vector<std::vector<String>>& styles = styles_by_type[pair.first];
        std::unordered_map<String, size_t, StringHasher> style_index;
        for (const String& id : pair.second) {
            const String& style = cache.at(id).style;
            const auto known = style_index.find(style);
            if (!style.is_empty() && known != style_index.end()) {
                styles[known->second].push_back(id);
                continue;
            }
            style_index[style] = styles.size();
            styles.push_back({id});
        }
    }
}

StructureInfo StructureDb::_parse_row(const Dictionary &p_data) {
    IdRegistry* id_reg = IdRegistry::get_singleton();
    StructureInfo info;
    String structure_id = String(p_data.get("id", ""));
    info.type = String(p_data.get("type", ""));
    info.placement_rotations = parse_placement_rotations(p_data, structure_id);
    info.feature_spawns = FeatureDb::parse_spawns(p_data.get("feature_spawns", Array()));
    info.style = String(p_data.get("style", ""));
    info.loot_set = String(p_data.get("loot_set", ""));
    info.wild = static_cast<bool>(p_data.get("wild", false));
    info.entrances = parse_structure_entrances(p_data, structure_id);
    info.dungeon_room_entrance_mask = parse_dungeon_room_entrance_mask(p_data, structure_id);
    info.size = variant_to_vector2i(p_data.get("size", Array()), Vector2i(WorldCoords::CHUNK_SIZE, WorldCoords::CHUNK_SIZE));
    if (!is_valid_structure_size(info.size)) {
        UtilityFunctions::push_error("[StructureDb] Invalid structure size for ", structure_id, ".");
        return info;
    }

    if (id_reg) {
        id_reg->register_string(structure_id);
    }

    Variant levels_var = p_data.get("levels", Variant());
    if (levels_var.get_type() != Variant::DICTIONARY) {
        UtilityFunctions::push_error("[StructureDb] Missing levels dictionary for ", structure_id, ".");
        return StructureInfo();
    }
    Dictionary levels = levels_var;
    Array keys = levels.keys();
    for (int i = 0; i < keys.size(); i++) {
        Variant key_var = keys[i];
        Variant value = levels[key_var];
        if (value.get_type() != Variant::DICTIONARY) {
            UtilityFunctions::push_error("[StructureDb] Invalid level in ", structure_id, ".");
            return StructureInfo();
        }
        int z = variant_to_level(key_var);
        Dictionary level_data = value;
        StructureLevelInfo level = parse_level(level_data, structure_id, id_reg, info.size);
        if (level.ground.empty()) {
            return StructureInfo();
        }
        info.levels[z] = std::move(level);
    }

    auto level_zero_it = info.levels.find(0);
    if (level_zero_it != info.levels.end()) {
        info.rules = level_zero_it->second.rules;
        info.size = level_zero_it->second.size;
    }
    return info;
}

Dictionary StructureDb::get_levels(const String &p_id) const {
    Dictionary result;
    const StructureInfo* info = get_info(p_id);
    if (!info) return result;

    for (const auto& pair : info->levels) {
        const int z = pair.first;
        const StructureLevelInfo& level = pair.second;

        Dictionary level_data;
        level_data["blueprint"] = level.blueprint;
        if (!level.object_blueprint.is_empty()) level_data["objects"] = level.object_blueprint;
        level_data["palette"] = level.palette;

        if (!level.rule_groups.is_empty()) {
            level_data["rules"] = level.rule_groups.duplicate(true);
        }

        result[String::num_int64(z)] = level_data;
    }

    return result;
}

String StructureDb::get_structure_type(const String &p_id) const {
    const StructureInfo* info = get_info(p_id);
    return info ? info->type : "";
}

Array StructureDb::get_structure_types() const {
    std::vector<String> types;
    types.reserve(structures_by_type.size());
    for (const auto& pair : structures_by_type) {
        if (!pair.first.is_empty()) {
            types.push_back(pair.first);
        }
    }
    std::sort(types.begin(), types.end());

    Array result;
    for (const String& type : types) {
        result.push_back(type);
    }
    return result;
}

Array StructureDb::get_dungeon_room_entrances(const String& p_structure_id) const {
    Array result;
    const uint8_t mask = get_dungeon_room_entrance_mask(p_structure_id);
    if (mask & DUNGEON_ROOM_ENTRANCE_NORTH) {
        result.push_back("north");
    }
    if (mask & DUNGEON_ROOM_ENTRANCE_EAST) {
        result.push_back("east");
    }
    if (mask & DUNGEON_ROOM_ENTRANCE_SOUTH) {
        result.push_back("south");
    }
    if (mask & DUNGEON_ROOM_ENTRANCE_WEST) {
        result.push_back("west");
    }
    return result;
}

const StructureInfo* StructureDb::get_structure_info(const String &p_id) const {
    return get_info(p_id);
}

const std::vector<String>* StructureDb::get_structure_ids_by_type(const String& p_type) const {
    auto it = structures_by_type.find(p_type);
    return it != structures_by_type.end() ? &it->second : nullptr;
}

String StructureDb::pick_structure_of_type(const String& p_type, uint64_t p_hash) const {
    auto it = styles_by_type.find(p_type);
    if (it == styles_by_type.end()) return "";
    const std::vector<String>& style = it->second[p_hash % it->second.size()];
    return style[p_hash / it->second.size() % style.size()];
}

uint8_t StructureDb::get_dungeon_room_entrance_mask(const String& p_structure_id) const {
    const StructureInfo* info = get_info(p_structure_id);
    return info ? info->dungeon_room_entrance_mask : DUNGEON_ROOM_ENTRANCE_ALL;
}

Vector2i StructureDb::get_structure_size(const String &p_structure_id) const {
    const StructureInfo* info = get_info(p_structure_id);
    return info ? info->size : Vector2i();
}

TileCell StructureDb::get_cell_at(const String &p_structure_id, int p_x, int p_y, int p_z, uint32_t p_position_hash) const {
    TileCell cell;
    const StructureInfo* info = get_info(p_structure_id);
    if (!info) return cell;

    auto level_it = info->levels.find(p_z);
    if (level_it == info->levels.end()) return cell;
    const StructureLevelInfo& level = level_it->second;
    if (p_x < 0 || p_x >= level.size.x || p_y < 0 || p_y >= level.size.y) return cell;

    IdRegistry* id_reg = IdRegistry::get_singleton();
    TileGroupDb* tg_db = TileGroupDb::get_singleton();
    const auto lay = [&](const StructureTile& p_tile) {
        if (p_tile.tile == 0) return;
        cell.place(p_tile.tile);
        if (p_position_hash == 0 || p_tile.tile_group == 0 || !id_reg || !tg_db) return;
        const TileGroupInfo* group = tg_db->get_tile_group(id_reg->get_string(p_tile.tile_group));
        if (!group || group->total_weight <= 0) return;
        uint32_t roll = p_position_hash % static_cast<uint32_t>(group->total_weight);
        for (const TileGroupEntryInfo& entry : group->entries) {
            if (entry.weight <= 0) continue;
            if (roll < static_cast<uint32_t>(entry.weight)) {
                cell.place(entry.tile_id);
                return;
            }
            roll -= entry.weight;
        }
    };
    const int index = p_y * level.size.x + p_x;
    lay(level.ground[index]);
    if (!level.objects.empty()) lay(level.objects[index]);
    return cell;
}

}

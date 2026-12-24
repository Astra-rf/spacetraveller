#include "loot_set_db.h"
#include "loot_db.h"
#include "tile_db.h"
#include "core/id_registry.h"
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

namespace godot {

template<> LootSetDb* DataBase<LootSetInfo, LootSetDb>::singleton = nullptr;

void LootSetDb::_bind_methods() {
    ClassDB::bind_static_method("LootSetDb", D_METHOD("get_singleton"), &LootSetDb::get_singleton);
    ClassDB::bind_method(D_METHOD("initialize_data"), &LootSetDb::initialize_data);
    ClassDB::bind_method(D_METHOD("get_ids"), &LootSetDb::get_ids);
    ClassDB::bind_method(D_METHOD("get_loot_table", "set", "tile"), &LootSetDb::get_loot_table_name);
}

LootSetDb::LootSetDb() {}
LootSetDb::~LootSetDb() {}

void LootSetDb::initialize_data() {
    DataBase<LootSetInfo, LootSetDb>::initialize_data("res://data/loot_sets");
    for (const auto& pair : cache) {
        for (const LootSetInfo::Character& character : pair.second.characters) {
            if (!get_info(character.set)) UtilityFunctions::push_error("[LootSetDb] Unknown character in loot set ", pair.first, ": ", character.set);
        }
    }
}

LootSetInfo LootSetDb::_parse_row(const Dictionary &p_data) {
    LootSetInfo info;
    IdRegistry* reg = IdRegistry::get_singleton();
    const Dictionary tiles = p_data.get("tiles", Dictionary());
    const Array ids = tiles.keys();
    for (int i = 0; i < ids.size(); i++) {
        const String tile = ids[i], table = tiles[ids[i]];
        if (!TileDb::get_singleton()->get_tile_info(tile)) {
            UtilityFunctions::push_error("[LootSetDb] Unknown tile in loot set ", p_data["id"], ": ", tile);
        } else if (!table.is_empty() && !LootDb::get_singleton()->get_loot_table(table)) {
            UtilityFunctions::push_error("[LootSetDb] Unknown loot table in loot set ", p_data["id"], ": ", table);
        } else {
            info.tables[reg->get_id(tile)] = table.is_empty() ? 0 : reg->get_id(table);
        }
    }
    info.fill.empty = float(p_data.get("empty", 1.0));
    info.fill.full = float(p_data.get("full", 1.0));

    const Dictionary characters = p_data.get("characters", Dictionary());
    const Array sets = characters.keys();
    for (int i = 0; i < sets.size(); i++) info.characters.push_back({sets[i], int(characters[sets[i]])});
    return info;
}

String LootSetDb::pick_character(const String &p_set, Rng::Seeded &p_rng) const {
    const LootSetInfo* set = p_set.is_empty() ? nullptr : get_info(p_set);
    if (!set || set->characters.empty()) return p_set;
    int total = 0;
    for (const LootSetInfo::Character& character : set->characters) total += character.weight;
    int roll = p_rng.range(1, total);
    for (const LootSetInfo::Character& character : set->characters) {
        roll -= character.weight;
        if (roll <= 0) return character.set;
    }
    return String();
}

LootFill LootSetDb::get_fill(const String &p_set) const {
    const LootSetInfo* set = p_set.is_empty() ? nullptr : get_info(p_set);
    return set ? set->fill : LootFill();
}

uint16_t LootSetDb::get_loot_table(const String &p_character, const String &p_set, uint16_t p_tile) const {
    for (const String& id : {p_character, p_set}) {
        const LootSetInfo* set = id.is_empty() ? nullptr : get_info(id);
        if (!set) continue;
        const auto found = set->tables.find(p_tile);
        if (found != set->tables.end()) return found->second;
    }
    const TileInfo* tile = TileDb::get_singleton()->get_tile_info(p_tile);
    return tile ? tile->spawn_loot_table : 0;
}

String LootSetDb::get_loot_table_name(const String &p_set, const String &p_tile) const {
    IdRegistry* reg = IdRegistry::get_singleton();
    const uint16_t table = get_loot_table(String(), p_set, reg->get_id(p_tile));
    return table != 0 ? reg->get_string(table) : String();
}

}

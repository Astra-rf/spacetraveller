#include "tile_group_db.h"
#include "tile_db.h"
#include "core/id_registry.h"
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

namespace godot {

template<> TileGroupDb* DataBase<TileGroupInfo, TileGroupDb>::singleton = nullptr;

void TileGroupDb::_bind_methods() {
    ClassDB::bind_static_method("TileGroupDb", D_METHOD("get_singleton"), &TileGroupDb::get_singleton);
    ClassDB::bind_method(D_METHOD("initialize_data"), &TileGroupDb::initialize_data);
    ClassDB::bind_method(D_METHOD("get_ids"), &TileGroupDb::get_ids);
    ClassDB::bind_method(D_METHOD("get_first_tile", "id"), &TileGroupDb::get_first_tile);
    ClassDB::bind_method(D_METHOD("get_chances", "id"), &TileGroupDb::get_chances);
    ClassDB::bind_method(D_METHOD("is_object", "id"), &TileGroupDb::is_object);
}

TileGroupDb::TileGroupDb() {}
TileGroupDb::~TileGroupDb() {}

TileGroupInfo TileGroupDb::_parse_row(const Dictionary &p_data) {
    TileGroupInfo info;
    info.id = String(p_data.get("id", ""));

    IdRegistry* id_reg = IdRegistry::get_singleton();
    if (!id_reg) return info;

    Variant entries_var = p_data.get("entries", Array());
    if (entries_var.get_type() == Variant::ARRAY) {
        Array entries = entries_var;
        for (int i = 0; i < entries.size(); i++) {
            if (entries[i].get_type() != Variant::DICTIONARY) continue;

            Dictionary entry_data = entries[i];
            String tile = String(entry_data.get("tile", entry_data.get("tile_id", "")));
            if (tile.is_empty()) {
                UtilityFunctions::push_error("[TileGroupDb] Entry in tile group ", info.id, " has no tile");
                continue;
            }

            TileGroupEntryInfo entry;
            entry.tile_id = id_reg->register_string(tile);
            entry.weight = static_cast<int>(entry_data.get("weight", Variant(1)));
            entry.patch = entry_data.get("patch", false);
            entry.patch_size = entry_data.get("patch_size", 1.0);
            if (entry.weight <= 0) continue;

            info.total_weight += entry.weight;
            info.entries.push_back(entry);
        }
    }

    if (info.entries.empty() || info.total_weight <= 0) {
        UtilityFunctions::push_error("[TileGroupDb] Tile group has no rollable entries: ", info.id);
    }

    return info;
}

String TileGroupDb::get_first_tile(const String &p_id) const {
    const TileGroupInfo* info = get_tile_group(p_id);
    return info && !info->entries.empty() ? IdRegistry::get_singleton()->get_string(info->entries[0].tile_id) : String();
}

Dictionary TileGroupDb::get_chances(const String &p_id) const {
    Dictionary chances;
    const TileGroupInfo* info = get_tile_group(p_id);
    if (!info) return chances;
    for (const TileGroupEntryInfo& entry : info->entries) {
        const String tile = IdRegistry::get_singleton()->get_string(entry.tile_id);
        chances[tile] = double(chances.get(tile, 0.0)) + double(entry.weight) / info->total_weight;
    }
    return chances;
}

const TileGroupInfo* TileGroupDb::get_tile_group(const String &p_id) const {
    return get_info(p_id);
}

bool TileGroupDb::is_object(const String &p_id) const {
    const TileGroupInfo* info = get_tile_group(p_id);
    const TileInfo* first = info && !info->entries.empty() ? TileDb::get_singleton()->get_tile_info(info->entries[0].tile_id) : nullptr;
    return first && first->is_object;
}

}

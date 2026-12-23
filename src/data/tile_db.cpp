#include "tile_db.h"
#include "core/id_registry.h"
#include "core/sprite_list.h"
#include "tool_quality_db.h"
#include <algorithm>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

namespace godot {

template<> TileDb* DataBase<TileInfo, TileDb>::singleton = nullptr;

void TileDb::_bind_methods() {
    ClassDB::bind_static_method("TileDb", D_METHOD("get_singleton"), &TileDb::get_singleton);
    ClassDB::bind_method(D_METHOD("initialize_data"), &TileDb::initialize_data);
    ClassDB::bind_method(D_METHOD("get_atlas_coords", "id"), &TileDb::get_atlas_coords);
    ClassDB::bind_method(D_METHOD("is_solid", "id"), &TileDb::is_solid);
    ClassDB::bind_method(D_METHOD("has_tag", "id", "tag"), static_cast<bool (TileDb::*)(const String&, const String&) const>(&TileDb::has_tag));
    ClassDB::bind_method(D_METHOD("get_tile_name", "id"), &TileDb::get_tile_name);
    ClassDB::bind_method(D_METHOD("get_smash_loot_table", "id"), &TileDb::get_smash_loot_table);
    ClassDB::bind_method(D_METHOD("get_spawn_loot_table", "id"), &TileDb::get_spawn_loot_table);
    ClassDB::bind_method(D_METHOD("get_tool_data", "id"), &TileDb::get_tool_data);
    ClassDB::bind_method(D_METHOD("has_tool_quality", "id", "quality"), &TileDb::has_tool_quality);
    ClassDB::bind_method(D_METHOD("get_tile_rarity", "id"), &TileDb::get_tile_rarity);
    ClassDB::bind_method(D_METHOD("get_ids"), &TileDb::get_ids);
}

TileDb::TileDb() {
}

TileDb::~TileDb() {
}

bool TileDb::_validate_row(
    const Dictionary& p_data,
    String& r_error
) const {
    if (p_data.has("rarity")) {
        if (p_data["rarity"].get_type() != Variant::STRING) {
            r_error = "field 'rarity' must be a string";
            return false;
        }
        RarityTier rarity;
        if (!rarity_from_string(String(p_data["rarity"]), rarity)) {
            r_error = "field 'rarity' must be common, rare, epic, or legendary";
            return false;
        }
    }
    if (!p_data.has("tool")) return true;
    if (p_data["tool"].get_type() != Variant::DICTIONARY) {
        r_error = "capability 'tool' must be an object";
        return false;
    }
    const Dictionary tool = p_data["tool"];
    if (!tool.has("qualities") ||
        tool["qualities"].get_type() != Variant::ARRAY) {
        r_error = "capability 'tool.qualities' must be a non-empty array";
        return false;
    }
    const Array qualities = tool["qualities"];
    if (qualities.is_empty()) {
        r_error = "capability 'tool.qualities' must be a non-empty array";
        return false;
    }
    ToolQualityDb* quality_db = ToolQualityDb::get_singleton();
    for (int i = 0; i < qualities.size(); ++i) {
        if (qualities[i].get_type() != Variant::STRING) {
            r_error = "capability 'tool.qualities' entries must be strings";
            return false;
        }
        const String quality = String(qualities[i]).strip_edges();
        if (quality.is_empty() || !quality_db ||
            !quality_db->get_quality_info(quality)) {
            r_error = "capability 'tool.qualities' references unknown quality '" +
                quality + "'";
            return false;
        }
    }
    return true;
}

TileInfo TileDb::_parse_row(const Dictionary &p_data) {
    TileInfo info;

    info.name = p_data.get("name", "");
    if (p_data.has("rarity")) {
        rarity_from_string(String(p_data["rarity"]), info.rarity);
    }

    info.atlas_variants = SpriteList::find_all("tiles", p_data["id"]);
    info.autotile = SpriteList::is_autotile("tiles", p_data["id"]);
    info.tall = SpriteList::is_tall("tiles", p_data["id"]);
    info.casts_shadow = p_data.get("casts_shadow", false);
    info.solid = p_data.get("solid", false);
    info.tags = _parse_tags(p_data.get("tags", Array()));
    TagRegistry* tag_reg = TagRegistry::get_singleton();
    if (tag_reg) {
        uint16_t hidden_items_tag = tag_reg->get_tag_id("HIDDEN_ITEMS");
        uint16_t transparent_tag = tag_reg->get_tag_id("TRANSPARENT");
        info.hides_items = TagRegistry::has_tag(hidden_items_tag, info.tags);
        info.transparent = TagRegistry::has_tag(transparent_tag, info.tags);
        const auto has = [&](const char* p_tag) { return TagRegistry::has_tag(tag_reg->get_tag_id(p_tag), info.tags); };
        info.is_floor = !p_data.has("floor") && !info.solid && (has("FLOOR") || has("GROUND")) && !has("SMASHABLE");
    }
    info.sleep_recovery = p_data.get("sleep_recovery", 1.0f);
    info.comfort = p_data.get("comfort", 0);
    info.light = parse_light_emission(p_data.get("light", Variant()));
    if (p_data.has("tool")) {
        const Dictionary tool = p_data["tool"];
        const Array qualities = tool["qualities"];
        IdRegistry* registry = IdRegistry::get_singleton();
        for (int i = 0; registry && i < qualities.size(); ++i) {
            const uint16_t id = registry->register_string(
                String(qualities[i]).strip_edges());
            if (id != 0) info.tool.qualities.push_back(id);
        }
    }
    String joins = String(p_data.get("joins", ""));
    if (!joins.is_empty() && IdRegistry::get_singleton()) {
        info.joins = IdRegistry::get_singleton()->register_string(joins);
    }
    info.joins_unseen = p_data.get("joins_unseen", false);
    String floor = String(p_data.get("floor", ""));
    if (!floor.is_empty() && IdRegistry::get_singleton()) {
        info.floor = IdRegistry::get_singleton()->register_string(floor);
    }
    const Array faces = p_data.get("faces", Array());
    for (int i = 0; IdRegistry::get_singleton() && i < faces.size(); ++i) {
        info.faces.push_back(IdRegistry::get_singleton()->register_string(faces[i]));
    }
    String smash_loot_table = String(p_data.get("smash_loot_table", ""));
    if (!smash_loot_table.is_empty() && IdRegistry::get_singleton()) {
        info.smash_loot_table = IdRegistry::get_singleton()->register_string(smash_loot_table);
    }
    String spawn_loot_table = String(p_data.get("spawn_loot_table", ""));
    if (!spawn_loot_table.is_empty() && IdRegistry::get_singleton()) {
        info.spawn_loot_table = IdRegistry::get_singleton()->register_string(spawn_loot_table);
    }
    String destroyed_to = String(p_data.get("destroyed_to", ""));
    if (!destroyed_to.is_empty() && IdRegistry::get_singleton()) {
        info.destroyed_to = IdRegistry::get_singleton()->register_string(destroyed_to);
    }
    String opens_to = String(p_data.get("opens_to", ""));
    if (!opens_to.is_empty() && IdRegistry::get_singleton()) {
        info.opens_to = IdRegistry::get_singleton()->register_string(opens_to);
    }
    String closes_to = String(p_data.get("closes_to", ""));
    if (!closes_to.is_empty() && IdRegistry::get_singleton()) {
        info.closes_to = IdRegistry::get_singleton()->register_string(closes_to);
    }
    
    if (IdRegistry::get_singleton()) {
        uint16_t id = IdRegistry::get_singleton()->register_string(p_data["id"]);
        if (id >= fast_cache.size()) {
            fast_cache.resize(id + 1);
        }
        fast_cache[id] = info;
    }
    return info;
}

const TileInfo* TileDb::get_tile_info(const String &p_id) const {
    return get_info(p_id);
}

const TileInfo* TileDb::get_tile_info(uint16_t p_id) const {
    if (p_id < fast_cache.size()) {
        return &fast_cache[p_id];
    }
    return nullptr;
}

Vector2i TileDb::get_atlas_coords(const String &p_id) const {
    const TileInfo* info = get_tile_info(p_id);
    if (info && !info->atlas_variants.empty()) return info->atlas_variants[0];
    return Vector2i(-1, -1);
}

bool TileDb::is_solid(const String &p_id) const {
    const TileInfo* info = get_tile_info(p_id);
    if (info) return info->solid;
    return false;
}

bool TileDb::has_tag(const String &p_id, const String &p_tag) const {
    const TileInfo* info = get_tile_info(p_id);
    if (!info) return false;
    
    TagRegistry *reg = TagRegistry::get_singleton();
    if (!reg) return false;
    
    uint16_t tag_id = reg->get_tag_id(p_tag);
    return TagRegistry::has_tag(tag_id, info->tags);
}

bool TileDb::has_tag(uint16_t p_id, uint16_t p_tag) const {
    const TileInfo* info = get_tile_info(p_id);
    return info && TagRegistry::has_tag(p_tag, info->tags);
}

bool TileDb::hides_items_at(uint16_t p_id) const {
    const TileInfo* info = get_tile_info(p_id);
    return info ? info->hides_items : false;
}

String TileDb::get_tile_name(const String &p_id) const {
    const TileInfo* info = get_tile_info(p_id);
    return (info && !info->name.is_empty()) ? info->name : p_id;
}

String TileDb::get_smash_loot_table(const String &p_id) const {
    const TileInfo* info = get_tile_info(p_id);
    IdRegistry* reg = IdRegistry::get_singleton();
    return (info && reg && info->smash_loot_table != 0) ? reg->get_string(info->smash_loot_table) : String();
}

String TileDb::get_spawn_loot_table(const String &p_id) const {
    const TileInfo* info = get_tile_info(p_id);
    IdRegistry* reg = IdRegistry::get_singleton();
    return (info && reg && info->spawn_loot_table != 0) ? reg->get_string(info->spawn_loot_table) : String();
}

Dictionary TileDb::get_tool_data(const String& p_id) const {
    Dictionary result;
    const TileInfo* info = get_tile_info(p_id);
    if (!info || info->tool.qualities.empty()) return result;

    Array qualities;
    IdRegistry* registry = IdRegistry::get_singleton();
    ToolQualityDb* quality_db = ToolQualityDb::get_singleton();
    for (uint16_t id : info->tool.qualities) {
        const String quality = registry ? registry->get_string(id) : String();
        if (quality.is_empty()) continue;
        Dictionary entry;
        entry["id"] = quality;
        entry["name"] = quality_db
            ? quality_db->get_display_name(quality)
            : quality.capitalize();
        qualities.push_back(entry);
    }
    result["rarity"] = rarity_to_string(info->rarity);
    result["qualities"] = qualities;
    return result;
}

const ToolProviderInfo* TileDb::get_tool_info(const String& p_id) const {
    const TileInfo* info = get_tile_info(p_id);
    return info && !info->tool.qualities.empty() ? &info->tool : nullptr;
}

const ToolProviderInfo* TileDb::get_tool_info(uint16_t p_id) const {
    const TileInfo* info = get_tile_info(p_id);
    return info && !info->tool.qualities.empty() ? &info->tool : nullptr;
}

bool TileDb::has_tool_quality(
    const String& p_id,
    const String& p_quality
) const {
    const ToolProviderInfo* tool = get_tool_info(p_id);
    IdRegistry* registry = IdRegistry::get_singleton();
    const uint16_t quality = registry ? registry->get_id(p_quality) : 0;
    return tool && quality != 0 && std::find(
        tool->qualities.begin(), tool->qualities.end(), quality) !=
        tool->qualities.end();
}

String TileDb::get_tile_rarity(const String& p_id) const {
    const TileInfo* info = get_tile_info(p_id);
    return info ? rarity_to_string(info->rarity) : String();
}

}

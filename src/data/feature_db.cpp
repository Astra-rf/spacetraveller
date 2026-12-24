#include "feature_db.h"
#include <algorithm>
#include <godot_cpp/core/class_db.hpp>

namespace godot {

template<> FeatureDb* DataBase<FeaturePoolInfo, FeatureDb>::singleton = nullptr;

void FeatureDb::_bind_methods() {
    ClassDB::bind_static_method("FeatureDb", D_METHOD("get_singleton"), &FeatureDb::get_singleton);
    ClassDB::bind_method(D_METHOD("initialize_data"), &FeatureDb::initialize_data);
    ClassDB::bind_method(D_METHOD("get_ids"), &FeatureDb::get_ids);
}

FeatureDb::FeatureDb() {}
FeatureDb::~FeatureDb() {}

FeaturePoolInfo FeatureDb::_parse_row(const Dictionary &p_data) {
    FeaturePoolInfo info;
    info.id = String(p_data.get("id", ""));
    info.type = String(p_data.get("type", "structure_stamp"));

    Variant entries_var = p_data.get("entries", Array());
    if (entries_var.get_type() == Variant::ARRAY) {
        Array entries = entries_var;
        for (int i = 0; i < entries.size(); i++) {
            if (entries[i].get_type() != Variant::DICTIONARY) continue;

            Dictionary entry_data = entries[i];
            FeatureEntryInfo entry;
            entry.structure_id = String(entry_data.get("structure", entry_data.get("structure_id", "")));
            entry.tile_id = String(entry_data.get("tile", entry_data.get("tile_id", "")));
            entry.weight = static_cast<int>(entry_data.get("weight", Variant(1)));
            if (entry.weight < 0) entry.weight = 0;
            if (entry.weight <= 0) continue;
            if (entry.structure_id.is_empty() && entry.tile_id.is_empty()) continue;

            info.total_weight += entry.weight;
            info.entries.push_back(entry);
        }
    }

    return info;
}

std::vector<FeatureSpawnInfo> FeatureDb::parse_spawns(const Array& p_spawns) {
    std::vector<FeatureSpawnInfo> spawns;
    for (int i = 0; i < p_spawns.size(); i++) {
        if (p_spawns[i].get_type() != Variant::DICTIONARY) continue;
        const Dictionary data = p_spawns[i];
        FeatureSpawnInfo spawn;
        spawn.pool = String(data.get("pool", ""));
        spawn.placement = String(data.get("placement", ""));
        spawn.rotation_mode = String(data.get("rotation", "fixed"));
        spawn.chance = std::clamp(static_cast<float>(static_cast<double>(data.get("chance", 1.0))), 0.0f, 1.0f);
        spawn.candidates = static_cast<int>(data.get("candidates", 1));
        spawn.unique = static_cast<bool>(data.get("unique", false));

        const Array areas = data.get("areas", Array());
        for (int k = 0; k < areas.size(); k++) {
            if (areas[k].get_type() != Variant::DICTIONARY) continue;
            const Dictionary area_data = areas[k];
            FeatureAreaInfo area;
            area.id = String(area_data.get("id", ""));
            area.facing = String(area_data.get("facing", ""));
            area.origin = variant_to_vector2i(area_data.get("origin", Array()));
            area.size = variant_to_vector2i(area_data.get("size", Array()));
            if (area.origin.x < 0 || area.origin.y < 0 || area.size.x <= 0 || area.size.y <= 0) continue;
            spawn.areas.push_back(area);
        }
        if (spawn.pool.is_empty() || spawn.chance <= 0.0f || spawn.candidates <= 0) continue;
        spawns.push_back(spawn);
    }
    return spawns;
}

const FeaturePoolInfo* FeatureDb::get_feature_pool(const String &p_id) const {
    return get_info(p_id);
}

const FeatureEntryInfo* FeatureDb::pick_weighted_entry(const FeaturePoolInfo& p_pool, Rng::Seeded &p_rng) const {
    if (p_pool.entries.empty()) return nullptr;
    if (p_pool.total_weight <= 0) return &p_pool.entries.front();

    int roll = p_rng.range(1, p_pool.total_weight);
    for (const FeatureEntryInfo& entry : p_pool.entries) {
        if (entry.weight <= 0) continue;
        roll -= entry.weight;
        if (roll <= 0) {
            return &entry;
        }
    }

    return &p_pool.entries.front();
}

}

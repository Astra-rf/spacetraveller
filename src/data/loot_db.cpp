#include "loot_db.h"
#include "core/id_registry.h"
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/utility_functions.hpp>
#include <algorithm>
#include <numeric>

namespace godot {

template<> LootDb* DataBase<LootTableInfo, LootDb>::singleton = nullptr;

static const char* NOTHING = "nothing";

void LootDb::_bind_methods() {
    ClassDB::bind_static_method("LootDb", D_METHOD("get_singleton"), &LootDb::get_singleton);
    ClassDB::bind_method(D_METHOD("initialize_data"), &LootDb::initialize_data);
    ClassDB::bind_method(D_METHOD("get_ids"), &LootDb::get_ids);
    ClassDB::bind_method(D_METHOD("get_chances", "id"), &LootDb::get_chances);
    ClassDB::bind_method(D_METHOD("roll_table", "table_id", "world_seed", "pos", "stream"), &LootDb::roll_table_for_position);
}

LootDb::LootDb() {}
LootDb::~LootDb() {}

void LootDb::initialize_data() {
    fast_cache.clear();
    DataBase<LootTableInfo, LootDb>::initialize_data("res://data/loot_tables");

    IdRegistry* reg = IdRegistry::get_singleton();
    for (const auto& pair : cache) {
        const LootTableInfo& table = pair.second;
        for (const LootEntry& entry : table.entries) {
            if (entry.table_id != 0 && !get_loot_table(entry.table_id)) {
                UtilityFunctions::push_error("[LootDb] Unknown nested table_id in loot table ", table.id, ": ", reg ? reg->get_string(entry.table_id) : String::num_int64(entry.table_id));
            }
        }
    }
}

static int clamp_non_negative_int(const Variant &p_value, int p_default) {
    int value = int(p_value);
    return value < 0 ? p_default : value;
}

LootTableInfo LootDb::_parse_row(const Dictionary &p_data) {
    LootTableInfo info;
    info.id = String(p_data.get("id", ""));
    IdRegistry* reg = IdRegistry::get_singleton();
    if (reg && !info.id.is_empty()) {
        info.numeric_id = reg->register_string(info.id);
    }

    info.rolls_min = clamp_non_negative_int(p_data.get("rolls_min", 1), 1);
    info.rolls_max = clamp_non_negative_int(p_data.get("rolls_max", info.rolls_min), info.rolls_min);
    if (info.rolls_min > info.rolls_max) std::swap(info.rolls_min, info.rolls_max);
    info.allow_duplicates = bool(p_data.get("allow_duplicates", true));
    info.collection = bool(p_data.get("collection", false));

    Array entries = p_data.get("entries", Array());
    for (int i = 0; i < entries.size(); i++) {
        if (entries[i].get_type() != Variant::DICTIONARY) continue;
        Dictionary entry_data = entries[i];

        LootEntry entry;
        String item_id = String(entry_data.get("item_id", ""));
        String table_id = String(entry_data.get("table_id", ""));
        entry.none = bool(entry_data.get("none", false));
        entry.full = bool(entry_data.get("full", false));
        if (entry.none && (!item_id.is_empty() || !table_id.is_empty())) {
            UtilityFunctions::push_error("[LootDb] Entry in loot table ", info.id, " cannot combine none with item_id or table_id");
            continue;
        }
        if (reg && !item_id.is_empty()) entry.item_id = reg->get_id(item_id);
        if (reg && !table_id.is_empty()) entry.table_id = reg->register_string(table_id);

        if (!item_id.is_empty() && entry.item_id == 0) {
            UtilityFunctions::push_error("[LootDb] Unknown item_id in loot table ", info.id, ": ", item_id);
            continue;
        }
        if (entry.item_id == 0 && entry.table_id == 0 && !entry.none) {
            UtilityFunctions::push_error("[LootDb] Entry in loot table ", info.id, " has neither item_id, table_id, nor none");
            continue;
        }

        entry.weight = int(entry_data.get("weight", 1));
        entry.chance = float(entry_data.get("chance", 100.0)) / 100.0f;
        if (entry.weight <= 0) continue;
        entry.amount_min = int(entry_data.get("amount_min", entry_data.get("amount", 1)));
        entry.amount_max = int(entry_data.get("amount_max", entry.amount_min));
        if (entry.amount_min < 0) entry.amount_min = 0;
        if (entry.amount_max < 0) entry.amount_max = 0;
        if (entry.amount_min > entry.amount_max) std::swap(entry.amount_min, entry.amount_max);

        info.total_weight += entry.weight;
        info.entries.push_back(entry);
    }

    if (info.entries.empty() || info.total_weight <= 0) {
        UtilityFunctions::push_error("[LootDb] Loot table has no rollable entries: ", info.id);
    }

    if (info.numeric_id >= fast_cache.size()) {
        fast_cache.resize(info.numeric_id + 1);
    }
    if (info.numeric_id != 0) {
        fast_cache[info.numeric_id] = info;
    }

    return info;
}

const LootTableInfo* LootDb::get_loot_table(const String &p_id) const {
    return get_info(p_id);
}

const LootTableInfo* LootDb::get_loot_table(uint16_t p_id) const {
    if (p_id < fast_cache.size() && !fast_cache[p_id].id.is_empty()) {
        return &fast_cache[p_id];
    }
    return nullptr;
}

uint16_t LootDb::get_loot_table_id(const String &p_id) const {
    IdRegistry* reg = IdRegistry::get_singleton();
    return reg ? reg->get_id(p_id) : 0;
}

Dictionary LootDb::get_chances(const String &p_id) const {
    return _table_chances(get_loot_table_id(p_id), 0);
}

// Goes through every way a table without repeats can roll, adding up how often each entry is among
// the rolls, and returning how often all of them come up empty.
static double add_picks(const LootTableInfo& p_table, const std::vector<double>& p_empty, int p_rolls, double p_share, int p_weight, std::vector<bool>& r_used, std::vector<double>& r_picks) {
    if (p_rolls <= 0 || p_weight <= 0) return p_share;
    double all_empty = 0.0;
    for (size_t i = 0; i < p_table.entries.size(); i++) {
        if (r_used[i]) continue;
        const int weight = p_table.entries[i].weight;
        const double share = p_share * weight / p_weight;
        r_picks[i] += share;
        r_used[i] = true;
        all_empty += p_empty[i] * add_picks(p_table, p_empty, p_rolls - 1, share, p_weight - weight, r_used, r_picks);
        r_used[i] = false;
    }
    return all_empty;
}

Dictionary LootDb::_entry_chances(const LootEntry &p_entry, int p_depth) const {
    if (p_entry.table_id != 0) return _table_chances(p_entry.table_id, p_depth + 1);
    Dictionary chances;
    const double empty = p_entry.none ? 1.0 : p_entry.amount_min > 0 ? 0.0 : 1.0 / (p_entry.amount_max + 1);
    chances[NOTHING] = empty;
    if (!p_entry.none) chances[IdRegistry::get_singleton()->get_string(p_entry.item_id)] = 1.0 - empty;
    return chances;
}

Dictionary LootDb::_table_chances(uint16_t p_table_id, int p_depth) const {
    Dictionary chances;
    const LootTableInfo* table = get_loot_table(p_table_id);
    if (!table || p_depth > MAX_NESTED_DEPTH) {
        chances[NOTHING] = 1.0;
        return chances;
    }

    const size_t count = table->entries.size();
    std::vector<Dictionary> parts;
    std::vector<double> empty, picks(count, 0.0);
    for (const LootEntry& entry : table->entries) {
        parts.push_back(_entry_chances(entry, p_depth));
        empty.push_back(parts.back()[NOTHING]);
    }

    const bool repeats = !table->collection && table->allow_duplicates;
    const int spread = table->rolls_max - table->rolls_min + 1;
    double nothing = table->collection ? 1.0 : 0.0;
    if (table->collection) {
        for (size_t i = 0; i < count; i++) {
            picks[i] = table->entries[i].chance;
            nothing *= 1.0 - picks[i] * (1.0 - empty[i]);
        }
    } else if (repeats) {
        double empty_roll = 0.0;
        for (size_t i = 0; i < count; i++) {
            picks[i] = double(table->entries[i].weight) / table->total_weight;
            empty_roll += picks[i] * empty[i];
        }
        for (int rolls = table->rolls_min; rolls <= table->rolls_max; rolls++) nothing += Math::pow(empty_roll, double(rolls)) / spread;
    } else {
        std::vector<bool> used(count, false);
        for (int rolls = table->rolls_min; rolls <= table->rolls_max; rolls++) {
            nothing += add_picks(*table, empty, rolls, 1.0 / spread, table->total_weight, used, picks);
        }
    }

    for (size_t i = 0; i < count; i++) {
        const Array members = parts[i].keys();
        for (int k = 0; k < members.size(); k++) {
            const double known = chances.get(members[k], 0.0), share = picks[i] * double(parts[i][members[k]]);
            chances[members[k]] = repeats ? known + share : 1.0 - (1.0 - known) * (1.0 - share);
        }
    }
    if (repeats) {
        const Array members = chances.keys();
        for (int k = 0; k < members.size(); k++) {
            const double share = chances[members[k]];
            double missing = 0.0;
            for (int rolls = table->rolls_min; rolls <= table->rolls_max; rolls++) missing += Math::pow(1.0 - share, double(rolls)) / spread;
            chances[members[k]] = 1.0 - missing;
        }
    }
    chances[NOTHING] = nothing;
    return chances;
}

bool LootDb::roll_table(uint16_t p_table_id, Rng::Seeded &p_rng, std::vector<LootStack> &r_out, const LootFill &p_fill) const {
    return _roll_table_internal(p_table_id, p_rng, r_out, 0, p_fill);
}

bool LootDb::_roll_table_internal(uint16_t p_table_id, Rng::Seeded &p_rng, std::vector<LootStack> &r_out, int p_depth, const LootFill &p_fill) const {
    if (p_depth > MAX_NESTED_DEPTH) {
        UtilityFunctions::push_error("[LootDb] Nested loot table depth exceeded; possible cycle");
        return false;
    }

    const LootTableInfo* table = get_loot_table(p_table_id);
    if (!table || table->entries.empty() || table->total_weight <= 0) return false;

    if (table->collection) {
        bool any = false;
        for (const LootEntry& entry : table->entries) {
            if (p_rng.chance(entry.chance)) any = _roll_entry(entry, p_rng, r_out, p_depth) || any;
        }
        return any;
    }

    std::vector<float> weights;
    for (const LootEntry& entry : table->entries) {
        weights.push_back(entry.weight * (entry.none ? p_fill.empty : entry.full ? p_fill.full : 1.0f));
    }

    const int rolls = p_rng.range(table->rolls_min, table->rolls_max);
    bool produced = false;
    for (int roll_index = 0; roll_index < rolls; roll_index++) {
        float left = p_rng.unit() * std::accumulate(weights.begin(), weights.end(), 0.0f);
        int chosen = -1;
        for (size_t i = 0; i < weights.size() && left >= 0.0f; i++) {
            if (weights[i] <= 0.0f) continue;
            chosen = static_cast<int>(i);
            left -= weights[i];
        }
        if (chosen < 0) break;
        if (!table->allow_duplicates) weights[chosen] = 0.0f;
        produced = _roll_entry(table->entries[chosen], p_rng, r_out, p_depth) || produced;
    }

    return produced;
}

bool LootDb::_roll_entry(const LootEntry &p_entry, Rng::Seeded &p_rng, std::vector<LootStack> &r_out, int p_depth) const {
    if (p_entry.table_id != 0) return _roll_table_internal(p_entry.table_id, p_rng, r_out, p_depth + 1, LootFill());
    if (p_entry.item_id == 0) return false;

    const int amount = p_rng.range(p_entry.amount_min, p_entry.amount_max);
    if (amount <= 0) return false;
    r_out.push_back({p_entry.item_id, amount});
    return true;
}

Array LootDb::roll_table_for_position(const String &p_table_id, int p_world_seed, const Vector2i &p_pos, int p_stream) const {
    Array arr;
    uint16_t table_id = get_loot_table_id(p_table_id);
    if (table_id == 0) return arr;

    Rng::Seeded rng = Rng::at(static_cast<uint32_t>(p_world_seed), p_pos, static_cast<Rng::Stream>(p_stream));
    std::vector<LootStack> stacks;
    roll_table(table_id, rng, stacks);

    IdRegistry* reg = IdRegistry::get_singleton();
    if (!reg) return arr;
    for (const LootStack& stack : stacks) {
        Dictionary d;
        d["id"] = reg->get_string(stack.item_id);
        d["amount"] = stack.amount;
        arr.push_back(d);
    }
    return arr;
}

}

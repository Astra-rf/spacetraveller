#ifndef SPACETRAVELLER_FEATURE_DB_H
#define SPACETRAVELLER_FEATURE_DB_H

#include <godot_cpp/classes/object.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/vector2i.hpp>
#include <vector>
#include "database.h"
#include "core/rng.h"

namespace godot {

struct FeatureEntryInfo {
    String structure_id;
    String tile_id;
    int weight = 1;
};

struct FeaturePoolInfo {
    String id;
    String type = "structure_stamp";
    std::vector<FeatureEntryInfo> entries;
    int total_weight = 0;
};

struct FeatureAreaInfo {
    String id;
    String facing;
    Vector2i origin;
    Vector2i size;
};

// Features that chunks place by themselves, or that a structure puts in the areas it sets aside.
struct FeatureSpawnInfo {
    String pool;
    String placement;
    String rotation_mode;
    float chance = 0.0f;
    int candidates = 0;
    bool unique = false;
    std::vector<FeatureAreaInfo> areas;
};

class FeatureDb : public Object, public DataBase<FeaturePoolInfo, FeatureDb> {
    GDCLASS(FeatureDb, Object)

protected:
    static void _bind_methods();
    virtual FeaturePoolInfo _parse_row(const Dictionary &p_data) override;

public:
    FeatureDb();
    ~FeatureDb();

    void initialize_data() { DataBase<FeaturePoolInfo, FeatureDb>::initialize_data("res://data/features"); }
    Array get_ids() const { return DataBase<FeaturePoolInfo, FeatureDb>::get_ids(); }

    static std::vector<FeatureSpawnInfo> parse_spawns(const Array& p_spawns);
    const FeaturePoolInfo* get_feature_pool(const String &p_id) const;
    const FeatureEntryInfo* pick_weighted_entry(const FeaturePoolInfo& p_pool, Rng::Seeded &p_rng) const;
};

}

#endif // SPACETRAVELLER_FEATURE_DB_H

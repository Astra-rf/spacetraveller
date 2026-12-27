#ifndef SPACETRAVELLER_TILE_DB_H
#define SPACETRAVELLER_TILE_DB_H

#include <godot_cpp/classes/object.hpp>
#include "database.h"
#include "light_emission.h"
#include "rarity.h"
#include "tool_provider.h"

namespace godot {

struct TileInfo {
    String name;
    std::vector<Vector2i> atlas_variants;
    bool autotile = false;
    uint16_t joins = 0; // Tiles with the same value connect to each other
    bool joins_unseen = false; // Also connects to tiles the player has not seen
    bool casts_shadow = false;
    bool tall = false;
    bool is_object = false; // Stands on the ground instead of being it
    bool bears_objects = false;
    std::vector<uint16_t> faces; // Turns toward these "joins" groups. The variants are then south, west, north, east
    bool solid;
    std::vector<uint16_t> tags;
    uint16_t smash_loot_table = 0;
    uint16_t spawn_loot_table = 0;
    uint16_t destroyed_to = 0;
    uint16_t opens_to = 0;
    uint16_t closes_to = 0;
    bool hides_items = false;
    bool transparent = false;
    float sleep_recovery = 1.0f;
    int comfort = 0;
    LightEmissionInfo light;
    ToolProviderInfo tool;
    RarityTier rarity = RarityTier::COMMON;
};

class TileDb : public Object, public DataBase<TileInfo, TileDb> {
    GDCLASS(TileDb, Object)

protected:
    static void _bind_methods();
    virtual TileInfo _parse_row(const Dictionary &p_data) override;
    bool _validate_row(const Dictionary& p_data, String& r_error) const override;

    std::vector<TileInfo> fast_cache;

    static void find_sprites(TileInfo& r_info, const String& p_id);

public:
    TileDb();
    ~TileDb();

    void initialize_data() { fast_cache.clear(); DataBase::initialize_data("res://data/tiles"); }
    void refresh_sprites(); // After the tileset has changed
    Array get_ids() const { return DataBase::get_ids(); }

    // Fast C++ access
    const TileInfo* get_tile_info(const String &p_id) const;
    const TileInfo* get_tile_info(uint16_t p_id) const;

    // GDScript/Standard access
    Vector2i get_atlas_coords(const String &p_id) const;
    bool is_solid(const String &p_id) const;
    bool is_object(const String &p_id) const;
    bool has_tag(const String &p_id, const String &p_tag) const;
    bool has_tag(uint16_t p_id, uint16_t p_tag) const;
    bool hides_items_at(uint16_t p_id) const;
    String get_tile_name(const String &p_id) const;
    String get_smash_loot_table(const String &p_id) const;
    Dictionary get_tool_data(const String& p_id) const;
    const ToolProviderInfo* get_tool_info(const String& p_id) const;
    const ToolProviderInfo* get_tool_info(uint16_t p_id) const;
    bool has_tool_quality(const String& p_id, const String& p_quality) const;
    String get_tile_rarity(const String& p_id) const;
};

}

#endif // ! SPACETRAVELLER_TILE_DB_H

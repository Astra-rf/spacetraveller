#ifndef SPACETRAVELLER_ITEM_DB_H
#define SPACETRAVELLER_ITEM_DB_H

#include <godot_cpp/classes/object.hpp>
#include "database.h"
#include "light_emission.h"
#include "rarity.h"
#include "tool_provider.h"
#include <cstdint>

namespace godot {

enum class ItemCapability : uint8_t {
    NONE = 0,
    WEAPON = 1 << 0,
    CLOTHING = 1 << 1,
    LIGHT = 1 << 2,
    TOOL = 1 << 3,
    MEDICINE = 1 << 4,
};

struct WeaponItemInfo {
    String attack_profile;
    float damage = 0.0f;
    float manipulation_load = 1.0f;
    int reach = 1;
};

struct ClothingSlotInfo {
    String part;
    String layer = "middle";
    float coverage = 1.0f;
    float bash = 0.0f;
    float cut = 0.0f;
    float pierce = 0.0f;
    float bash_transmission = 0.0f;
};

struct ItemInfo {
    String name;
    String description;
    Vector2i atlas;
    float weight = 0.0f;
    int price = 0;
    std::vector<uint16_t> tags;
    std::vector<ClothingSlotInfo> clothing_slots;
    String outfit; // Drawing of it on a person, in the "clothing" sheet
    String hat;    // The same in the "hat" and "hat_back" sheets
    String hat_fit; // Hats of the same shape share the hair drawn for them
    PackedStringArray hat_hides; // "hair" and "beard" if it covers them completely
    WeaponItemInfo weapon;
    String category_id;
    uint8_t capabilities = 0;
    LightEmissionInfo light;
    ToolProviderInfo tool;
    float medicine_quality = 0.0f; // How well it tends a wound, up to 1
    RarityTier rarity = RarityTier::COMMON;
};

class ItemDb : public Object, public DataBase<ItemInfo, ItemDb> {
    GDCLASS(ItemDb, Object)

protected:
    static void _bind_methods();
    virtual ItemInfo _parse_row(const Dictionary &p_data) override;
    bool _validate_row(const Dictionary& p_data, String& r_error) const override;

    std::vector<ItemInfo> fast_cache;

    static void find_sprites(ItemInfo& r_info, const String& p_id);

public:
    ItemDb();
    ~ItemDb();

    void initialize_data() { fast_cache.clear(); DataBase::initialize_data("res://data/items"); }
    void refresh_sprites(); // After the tileset has changed
    Array get_ids() const { return DataBase::get_ids(); }

    // Fast C++ access
    const ItemInfo* get_item_info(const String &p_id) const;
    const ItemInfo* get_item_info(uint16_t p_id) const;

    // GDScript/Standard access
    Vector2i get_atlas_coords(const String &p_id) const;
    String get_item_name(const String &p_id) const;
    String get_item_description(const String &p_id) const;
    int get_item_price(const String &p_id) const;
    Dictionary get_item_modifiers(const String &p_id) const;
    bool has_tag(const String &p_id, const String &p_tag) const;
    bool has_capability(const String& p_id, const String& p_capability) const;
    Array get_capabilities(const String& p_id) const;
    Dictionary get_clothing_data(const String &p_id) const;
    Array get_clothing_slots(const String &p_id) const;
    const std::vector<ClothingSlotInfo>* get_clothing_slots_info(const String &p_id) const;
    Dictionary get_weapon_data(const String &p_id) const;
    const WeaponItemInfo* get_weapon_info(const String& p_id) const;
    const LightEmissionInfo* get_light_info(const String& p_id) const;
    const LightEmissionInfo* get_light_info(uint16_t p_id) const;
    Dictionary get_tool_data(const String& p_id) const;
    const ToolProviderInfo* get_tool_info(const String& p_id) const;
    const ToolProviderInfo* get_tool_info(uint16_t p_id) const;
    bool has_tool_quality(const String& p_id, const String& p_quality) const;
    String get_item_rarity(const String& p_id) const;
    String get_item_category(const String& p_id) const;
};

}

#endif // ! SPACETRAVELLER_ITEM_DB_H

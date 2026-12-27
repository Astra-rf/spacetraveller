#include "entity_ledger.h"
#include "core/id_registry.h"
#include "core/sprite_list.h"
#include "data/item_db.h"
#include "data/race_db.h"
#include "data/weapon_profile_db.h"
#include "components/combat_math.h"

using namespace godot;

uint32_t EntityLedger::spawn_entity(const Vector2i& pos, uint16_t atlas_x, uint16_t atlas_y, const String& race_id) {
    return spawn_entity(pos, 0, atlas_x, atlas_y, race_id);
}

uint32_t EntityLedger::spawn_entity(const Vector2i& pos, int z, uint16_t atlas_x, uint16_t atlas_y, const String& race_id) {
    uint32_t id = entity_pool.create_entity(pos.x, pos.y, z, atlas_x, atlas_y);
    
    Anatomy::init(anatomy_data[id], race_id);
    Clothing::init(clothing_data[id]);
    Inventory::init(inventory_data[id]);

    float blood = 100.0f;
    float stam = 100.0f;
    RaceDb* race_db = RaceDb::get_singleton();
    if (race_db) {
        const RaceInfo* race = race_db->get_race_info(race_id);
        if (race) {
            blood = 100.0f * race->anatomy_scale;
            stam = race->base_stamina;
        }
    }
    Health::init(health_data[id], blood);
    Stamina::init(stamina_data[id], stam);

    Equipment::init(equipment_data[id]);
    combat_state_data[id] = CombatStateData();
    Physiology::init(physiology_data[id]);
    SocialMemory::init(social_data[id]);
    allegiance_data[id] = AllegianceData();
    return id;
}

uint32_t EntityLedger::spawn_player(const Vector2i& pos, uint16_t atlas_x, uint16_t atlas_y) {
    uint32_t id = entity_pool.create_player_entity(pos.x, pos.y, atlas_x, atlas_y);
    
    Anatomy::init(anatomy_data[id], "human");
    Clothing::init(clothing_data[id]);
    Inventory::init(inventory_data[id]);
    float blood = 100.0f;
    if (RaceDb* race_db = RaceDb::get_singleton()) {
        if (const RaceInfo* human = race_db->get_race_info("human")) {
            blood *= human->anatomy_scale;
        }
    }
    Health::init(health_data[id], blood);
    Stamina::init(stamina_data[id], 100.0f);
    tiredness_data[id] = TirednessData();
    Equipment::init(equipment_data[id]);
    combat_state_data[id] = CombatStateData();
    Physiology::init(physiology_data[id]);
    AllegianceData allegiance;
    allegiance.faction_id = "player";
    allegiance_data[id] = allegiance;
    
    return id;
}

void EntityLedger::find_sprite(uint32_t id) {
    Entity* entity = entity_pool.get_entity(id);
    if (!entity) return;
    const AnatomyData* anatomy = try_get_anatomy(id);
    const SocialProfileData* profile = try_get_social_profile(id);
    const bool is_player = id == EntityPool::PLAYER_ID;
    const String race_id = anatomy ? anatomy->race_id : String();
    const String job = profile ? profile->job : String();

    const Vector2i atlas = is_player || !anatomy
        ? SpriteList::find("entities", "player")
        : SpriteList::find_creature(race_id, job);
    entity->atlas_x = static_cast<uint16_t>(atlas.x);
    entity->atlas_y = static_cast<uint16_t>(atlas.y);

    AppearanceData* appearance = try_get_appearance(id);
    const String* person_gender = try_get_gender(id);
    if (!appearance || !person_gender) return;
    const WornLook worn = Clothing::get_look(clothing_data[id]);
    // Jobs without clothes are drawn as a single sprite
    if (is_player || !worn.outfit.is_empty()) {
        Appearance::find_sprites(*appearance, race_id + String("_") + *person_gender, worn);
    }
}

void EntityLedger::refresh_sprites() {
    for (uint32_t id : entity_pool.get_live_ids()) find_sprite(id);
}

void EntityLedger::destroy_entity(uint32_t id) {
    for (auto& pair : ai_data) {
        AIData& ai = pair.second;
        if (ai.target_entity_id == id) {
            ai.target_entity_id = EntityPool::INVALID_ID;
            if (ai.state == AIState::COMBAT || ai.state == AIState::FOLLOW || ai.state == AIState::FLEE) {
                ai.state = ai.home_state;
                if (ai.home_state == AIState::FOLLOW && ai.follow_leader_id != id) {
                    ai.target_entity_id = ai.follow_leader_id;
                }
            }
            ai.has_last_known_target_position = false;
            ai.lost_target_turns = 0;
        }
    }
    for (auto& pair : allegiance_data) pair.second.personal_relations.erase(id);
    anatomy_data.erase(id);
    clothing_data.erase(id);
    inventory_data.erase(id);
    health_data.erase(id);
    stamina_data.erase(id);
    tiredness_data.erase(id);
    effects_data.erase(id);
    equipment_data.erase(id);
    locomotion_data.erase(id);
    ai_data.erase(id);
    combat_style.erase(id);
    gender.erase(id);
    appearance_data.erase(id);
    entity_name.erase(id);
    friendship.erase(id);
    romance.erase(id);
    social_data.erase(id);
    social_profiles.erase(id);
    allegiance_data.erase(id);
    vendor_state.erase(id);
    lifecycle_class.erase(id);
    activity_data.erase(id);
    combat_state_data.erase(id);
    physiology_data.erase(id);
    
    entity_pool.destroy_entity(id);
}

bool EntityLedger::is_ambient(uint32_t id) const {
    auto it = lifecycle_class.find(id);
    return it != lifecycle_class.end() && it->second == EntityLifecycleClass::AMBIENT;
}

void EntityLedger::mark_ambient(uint32_t id) {
    if (entity_pool.contains(id)) lifecycle_class[id] = EntityLifecycleClass::AMBIENT;
}

void EntityLedger::promote_to_persistent(uint32_t id) {
    if (entity_pool.contains(id)) lifecycle_class[id] = EntityLifecycleClass::PERSISTENT;
}

InventoryData& EntityLedger::ensure_inventory(uint32_t id) {
    auto it = inventory_data.find(id);
    if (it != inventory_data.end()) return it->second;
    InventoryData& inv = inventory_data[id];
    Inventory::init(inv);
    return inv;
}

EffectsData& EntityLedger::ensure_effects(uint32_t id) {
    return effects_data[id];
}

SocialMemoryData& EntityLedger::ensure_social_memory(uint32_t id) {
    auto it = social_data.find(id);
    if (it != social_data.end()) return it->second;
    SocialMemoryData& memory = social_data[id];
    SocialMemory::init(memory);
    return memory;
}

VendorState& EntityLedger::ensure_vendor_state(uint32_t id) {
    return vendor_state[id];
}

bool EntityLedger::has_inventory(uint32_t id) const {
    return inventory_data.find(id) != inventory_data.end();
}

bool EntityLedger::is_alive(uint32_t id) const {
    const HealthData* hp = try_get_health(id);
    return hp && hp->alive;
}

bool EntityLedger::is_player(uint32_t id) const {
    return id == EntityPool::PLAYER_ID && entity_pool.contains(id);
}

bool EntityLedger::is_actor(uint32_t id) const {
    return entity_pool.contains(id) && try_get_locomotion(id) != nullptr;
}

bool EntityLedger::is_npc(uint32_t id) const {
    return entity_pool.contains(id) && id != EntityPool::PLAYER_ID && try_get_ai(id) != nullptr;
}

bool EntityLedger::is_combatant(uint32_t id) const {
    return entity_pool.contains(id)
        && try_get_anatomy(id) != nullptr
        && try_get_health(id) != nullptr
        && try_get_stamina(id) != nullptr
        && try_get_physiology(id) != nullptr
        && try_get_equipment(id) != nullptr;
}

bool EntityLedger::is_sapient(uint32_t id) const {
    const AnatomyData* anatomy = try_get_anatomy(id);
    if (!anatomy) return false;
    RaceDb* race_db = RaceDb::get_singleton();
    return race_db && race_db->has_tag(anatomy->race_id, "SAPIENT");
}

bool EntityLedger::has_core_components(uint32_t id) const {
    return entity_pool.contains(id)
        && anatomy_data.find(id) != anatomy_data.end()
        && inventory_data.find(id) != inventory_data.end()
        && health_data.find(id) != health_data.end()
        && stamina_data.find(id) != stamina_data.end()
        && physiology_data.find(id) != physiology_data.end()
        && equipment_data.find(id) != equipment_data.end();
}

bool EntityLedger::is_schedulable_actor(uint32_t id) const {
    if (!is_alive(id)) return false;
    if (id == EntityPool::PLAYER_ID) return validate_player(id);
    return validate_npc_actor(id);
}

bool EntityLedger::validate_player(uint32_t id) const {
    return id == EntityPool::PLAYER_ID
        && has_core_components(id)
        && try_get_locomotion(id) != nullptr;
}

bool EntityLedger::validate_npc_actor(uint32_t id) const {
    return id != EntityPool::PLAYER_ID
        && has_core_components(id)
        && try_get_locomotion(id) != nullptr
        && try_get_ai(id) != nullptr;
}

bool EntityLedger::validate_combatant(uint32_t id) const {
    return is_combatant(id) && is_alive(id);
}

int EntityLedger::get_inventory_item_amount(uint32_t id, const String& item_id) const {
    IdRegistry* reg = IdRegistry::get_singleton();
    if (!reg) return 0;

    auto it = inventory_data.find(id);
    if (it == inventory_data.end()) return 0;

    return Inventory::get_item_amount(it->second, reg->get_id(item_id));
}

void EntityLedger::init_relationship(uint32_t id) {
    if (friendship.find(id) != friendship.end() || romance.find(id) != romance.end()) {
        return; // already initialized; leave existing values unchanged
    }
    friendship[id] = RelationshipTuning::FRIENDSHIP_INITIAL;
    romance[id] = RelationshipTuning::ROMANCE_INITIAL;
}

void EntityLedger::init_social_profile(uint32_t id, const String& job, const String& dialogue_id) {
    SocialProfileData& profile = social_profiles[id];
    SocialProfile::init(profile);
    profile.job = job.is_empty() ? String("drifter") : job;
    profile.dialogue_id = dialogue_id;

}

bool EntityLedger::has_relationship(uint32_t id) const {
    return friendship.find(id) != friendship.end() || romance.find(id) != romance.end();
}

int EntityLedger::get_friendship(uint32_t id) const {
    auto it = friendship.find(id);
    if (it == friendship.end()) return RELATIONSHIP_SENTINEL;
    return it->second;
}

int EntityLedger::get_romance(uint32_t id) const {
    auto it = romance.find(id);
    if (it == romance.end()) return RELATIONSHIP_SENTINEL;
    return it->second;
}

void EntityLedger::set_friendship(uint32_t id, int value) {
    friendship[id] = CLAMP(value, RelationshipTuning::MIN_VALUE, RelationshipTuning::MAX_VALUE);
}

void EntityLedger::set_romance(uint32_t id, int value) {
    romance[id] = CLAMP(value, RelationshipTuning::MIN_VALUE, RelationshipTuning::MAX_VALUE);
}

Dictionary EntityLedger::get_anatomy(uint32_t id) const {
    auto it = anatomy_data.find(id);
    if (it == anatomy_data.end()) return Dictionary();
    return Anatomy::serialize(it->second);
}

Dictionary EntityLedger::get_clothing(uint32_t id) const {
    auto it = clothing_data.find(id);
    if (it == clothing_data.end()) return Dictionary();
    return Clothing::serialize(it->second);
}

Dictionary EntityLedger::get_equipment(uint32_t id) const {
    auto it = equipment_data.find(id);
    if (it == equipment_data.end()) return Dictionary();
    Dictionary result = Equipment::serialize(it->second);
    const AnatomyData* anatomy = try_get_anatomy(id);
    const float units = anatomy
        ? Anatomy::get_manipulation_units(*anatomy)
        : 0.0f;
    for (const WeaponHandling& handling :
        Equipment::get_weapon_handling(it->second, units)) {
        Dictionary slot = result.get(handling.slot_name, Dictionary());
        slot["manipulation_load"] = handling.load;
        slot["manipulation_allocated"] = handling.allocated;
        slot["handling_ratio"] = handling.ratio;
        slot["accuracy_modifier"] =
            Equipment::handling_accuracy_modifier(handling.ratio);
        slot["speed_multiplier"] =
            Equipment::handling_speed_multiplier(handling.ratio);
        slot["damage_multiplier"] =
            Equipment::handling_damage_multiplier(handling.ratio);
        result[handling.slot_name] = slot;
    }
    result["manipulation_units"] = units;
    return result;
}

Dictionary EntityLedger::get_inventory(uint32_t id) const {
    auto it = inventory_data.find(id);
    if (it == inventory_data.end()) return Dictionary();
    return Inventory::serialize(it->second);
}

Dictionary EntityLedger::get_health(uint32_t id) const {
    Dictionary d;
    auto it = health_data.find(id);
    if (it == health_data.end()) return d;
    d["current_blood"] = it->second.current_blood;
    d["max_blood"] = it->second.max_blood;
    d["blood"] = Health::get_blood_percent(it->second);
    d["alive"] = it->second.alive;
    return d;
}

Dictionary EntityLedger::get_stamina(uint32_t id) const {
    auto it = stamina_data.find(id);
    if (it == stamina_data.end()) return Dictionary();
    return Stamina::serialize(it->second);
}

Dictionary EntityLedger::get_physiology(uint32_t id) const {
    auto it = physiology_data.find(id);
    if (it == physiology_data.end()) return Dictionary();
    return Physiology::serialize(it->second);
}

Dictionary EntityLedger::get_effects(uint32_t id) const {
    auto it = effects_data.find(id);
    if (it == effects_data.end()) return Dictionary();
    return Effects::serialize(it->second);
}

Dictionary EntityLedger::get_social_profile(uint32_t id) const {
    auto it = social_profiles.find(id);
    if (it == social_profiles.end()) return Dictionary();
    return SocialProfile::serialize(it->second);
}

float EntityLedger::get_inventory_weight(uint32_t id) const {
    auto it = inventory_data.find(id);
    if (it == inventory_data.end()) return 0.0f;
    return Inventory::get_total_weight(it->second);
}

String EntityLedger::get_anatomy_part_name(uint32_t id, int part_index) const {
    auto it = anatomy_data.find(id);
    if (it == anatomy_data.end()) return "Unknown";
    return Anatomy::get_name(it->second, part_index);
}

bool EntityLedger::add_inventory_item(uint32_t id, const String& item_id, int amount) {
    IdRegistry* reg = IdRegistry::get_singleton();
    if (!reg) return false;
    
    auto it = inventory_data.find(id);
    if (it == inventory_data.end()) return false;
    
    return Inventory::add_item(it->second, reg->get_id(item_id), amount);
}

bool EntityLedger::remove_inventory_item(uint32_t id, const String& item_id, int amount) {
    IdRegistry* reg = IdRegistry::get_singleton();
    if (!reg) return false;
    
    auto it = inventory_data.find(id);
    if (it == inventory_data.end()) return false;
    
    return Inventory::remove_item(it->second, reg->get_id(item_id), amount);
}

bool EntityLedger::equip_clothing(uint32_t id, int part_index, const String& item_id, const String& layer) {
    auto anat_it = anatomy_data.find(id);
    auto cloth_it = clothing_data.find(id);
    if (anat_it == anatomy_data.end() || cloth_it == clothing_data.end()) return false;
    
    const bool equipped = Clothing::equip(cloth_it->second, anat_it->second, part_index, item_id, layer);
    find_sprite(id);
    return equipped;
}

bool EntityLedger::unequip_clothing(uint32_t id, const String& item_id) {
    auto it = clothing_data.find(id);
    if (it == clothing_data.end()) return false;
    const bool unequipped = Clothing::unequip(it->second, item_id);
    find_sprite(id);
    return unequipped;
}

bool EntityLedger::equip_clothing_by_string(uint32_t id, const String& item_id) {
    ItemDb* db = ItemDb::get_singleton();
    if (!db) return false;
    
    const std::vector<ClothingSlotInfo>* slots = db->get_clothing_slots_info(item_id);
    if (!slots || slots->empty()) return false;
    
    auto anat_it = anatomy_data.find(id);
    auto cloth_it = clothing_data.find(id);
    if (anat_it == anatomy_data.end() || cloth_it == clothing_data.end()) return false;
    
    const bool equipped = Clothing::equip_item(cloth_it->second, anat_it->second, item_id);
    find_sprite(id);
    return equipped;
}

bool EntityLedger::unequip_clothing_by_string(uint32_t id, const String& item_id) {
    return unequip_clothing(id, item_id);
}

static bool is_weapon_slot(const String& slot_name) {
    return slot_name == Equipment::MAIN_HAND_SLOT || slot_name == Equipment::OFF_HAND_SLOT;
}

bool EntityLedger::wield_weapon(uint32_t id, const String& slot_name, const String& item_id) {
    if (!is_weapon_slot(slot_name)) return false;
    const PhysiologyData* physiology = try_get_physiology(id);
    if (physiology && physiology->downed) return false;
    if (get_inventory_item_amount(id, item_id) <= 0) return false;

    ItemDb* db = ItemDb::get_singleton();
    if (!db) return false;
    if (!db->get_item_info(item_id)) return false;
    if (const WeaponItemInfo* weapon = db->get_weapon_info(item_id)) {
        WeaponProfileDb* profiles = WeaponProfileDb::get_singleton();
        if (!profiles || !profiles->get_profile_info(weapon->attack_profile)) return false;
    }

    auto anat_it = anatomy_data.find(id);
    auto equip_it = equipment_data.find(id);
    if (anat_it == anatomy_data.end() || equip_it == equipment_data.end()) return false;
    if (Equipment::is_slot_occupied(equip_it->second, slot_name)) return false;

    EquipmentData candidate = equip_it->second;
    if (!Equipment::equip(candidate, slot_name, item_id)) return false;
    const float units = Anatomy::get_manipulation_units(anat_it->second);
    if (!Equipment::can_retain_all_weapons(candidate, units)) return false;
    equip_it->second = std::move(candidate);
    return true;
}

bool EntityLedger::unwield_weapon(uint32_t id, const String& slot_name) {
    if (!is_weapon_slot(slot_name)) return false;
    const PhysiologyData* physiology = try_get_physiology(id);
    if (physiology && physiology->downed) return false;
    auto equip_it = equipment_data.find(id);
    if (equip_it == equipment_data.end()) return false;
    return Equipment::unequip(equip_it->second, slot_name);
}

bool EntityLedger::wield_weapon_by_string(uint32_t id, const String& item_id) {
    auto equip_it = equipment_data.find(id);
    if (equip_it == equipment_data.end()) return false;

    if (!Equipment::is_slot_occupied(equip_it->second, Equipment::MAIN_HAND_SLOT)) {
        return wield_weapon(id, Equipment::MAIN_HAND_SLOT, item_id);
    }
    if (!Equipment::is_slot_occupied(equip_it->second, Equipment::OFF_HAND_SLOT)) {
        return wield_weapon(id, Equipment::OFF_HAND_SLOT, item_id);
    }
    return false;
}

Dictionary EntityLedger::serialize() const {
    Dictionary data;
    Array entities;
    for (uint32_t id : entity_pool.get_live_ids()) {
        if (is_ambient(id)) continue;
        entities.push_back(serialize_entity(id));
    }
    data["entities"] = entities;
    return data;
}

void EntityLedger::deserialize(const Dictionary& data) {
    entity_pool.clear();
    anatomy_data.clear();
    clothing_data.clear();
    inventory_data.clear();
    health_data.clear();
    stamina_data.clear();
    tiredness_data.clear();
    effects_data.clear();
    equipment_data.clear();
    locomotion_data.clear();
    ai_data.clear();
    combat_style.clear();
    gender.clear();
    appearance_data.clear();
    entity_name.clear();
    friendship.clear();
    romance.clear();
    social_data.clear();
    social_profiles.clear();
    allegiance_data.clear();
    vendor_state.clear();
    lifecycle_class.clear();
    activity_data.clear();
    combat_state_data.clear();
    physiology_data.clear();

    Array entities = data.get("entities", Array());
    for (int i = 0; i < entities.size(); i++) {
        deserialize_entity(entities[i]);
    }
}

Dictionary EntityLedger::serialize_entity(uint32_t id) const {
    Dictionary data;
    const Entity* e = entity_pool.get_entity(id);
    if (!e) return data;

    data["id"] = static_cast<int64_t>(id);
    data["x"] = e->x;
    data["y"] = e->y;
    data["z"] = e->z;
    data["faces_right"] = e->faces_right;
    data["next_turn_time"] = e->next_turn_time;
    data["condition_time"] = e->condition_time;
    data["condition_recovery_multiplier"] =
        e->condition_recovery_multiplier;

    auto anat_it = anatomy_data.find(id);
    if (anat_it != anatomy_data.end()) {
        data["anatomy"] = Anatomy::serialize(anat_it->second);
    }

    auto cloth_it = clothing_data.find(id);
    if (cloth_it != clothing_data.end()) {
        data["clothing"] = Clothing::serialize(cloth_it->second);
    }

    auto inv_it = inventory_data.find(id);
    if (inv_it != inventory_data.end()) {
        data["inventory"] = Inventory::serialize(inv_it->second);
    }

    auto hp_it = health_data.find(id);
    if (hp_it != health_data.end()) {
        data["health"] = Health::serialize(hp_it->second);
    }

    auto stam_it = stamina_data.find(id);
    if (stam_it != stamina_data.end()) {
        data["stamina"] = Stamina::serialize(stam_it->second);
    }

    auto tired_it = tiredness_data.find(id);
    if (tired_it != tiredness_data.end()) {
        data["tiredness"] = Tiredness::serialize(tired_it->second);
    }

    auto fx_it = effects_data.find(id);
    if (fx_it != effects_data.end() && !fx_it->second.effects.empty()) {
        data["effects"] = Effects::serialize(fx_it->second);
    }

    auto eq_it = equipment_data.find(id);
    if (eq_it != equipment_data.end()) {
        data["equipment"] = Equipment::serialize(eq_it->second);
    }

    auto combat_it = combat_state_data.find(id);
    if (combat_it != combat_state_data.end()) {
        data["combat_state"] = CombatState::serialize(combat_it->second);
    }

    auto physiology_it = physiology_data.find(id);
    if (physiology_it != physiology_data.end()) {
        data["physiology"] = Physiology::serialize(physiology_it->second);
    }

    auto loco_it = locomotion_data.find(id);
    if (loco_it != locomotion_data.end()) {
        data["locomotion"] = Locomotion::serialize(loco_it->second);
    }

    auto ai_it = ai_data.find(id);
    if (ai_it != ai_data.end()) {
        data["ai"] = AIController::serialize(ai_it->second);
    }

    auto style_it = combat_style.find(id);
    if (style_it != combat_style.end()) {
        data["combat_style"] = style_it->second;
    }

    auto gender_it = gender.find(id);
    if (gender_it != gender.end()) {
        data["gender"] = gender_it->second;
    }

    if (const AppearanceData* appearance = try_get_appearance(id)) {
        data["appearance"] = Appearance::serialize(*appearance);
    }

    auto name_it = entity_name.find(id);
    if (name_it != entity_name.end()) {
        data["name"] = name_it->second;
    }

    auto fr_it = friendship.find(id);
    if (fr_it != friendship.end()) {
        data["friendship"] = fr_it->second;
    }

    auto ro_it = romance.find(id);
    if (ro_it != romance.end()) {
        data["romance"] = ro_it->second;
    }

    auto soc_it = social_data.find(id);
    if (soc_it != social_data.end()) {
        data["social"] = SocialMemory::serialize(soc_it->second);
    }

    auto profile_it = social_profiles.find(id);
    if (profile_it != social_profiles.end()) {
        data["social_profile"] = SocialProfile::serialize(profile_it->second);
    }

    auto allegiance_it = allegiance_data.find(id);
    if (allegiance_it != allegiance_data.end()) {
        data["allegiance"] = Allegiance::serialize(allegiance_it->second);
    }

    auto vendor_it = vendor_state.find(id);
    if (vendor_it != vendor_state.end()) {
        Dictionary vendor;
        vendor["funds"] = vendor_it->second.funds;
        vendor["credit"] = vendor_it->second.credit;
        Dictionary stock;
        IdRegistry* reg = IdRegistry::get_singleton();
        if (reg) {
            for (const auto& pair : vendor_it->second.stock) {
                if (pair.second > 0) {
                    stock[reg->get_string(pair.first)] = pair.second;
                }
            }
        }
        vendor["stock"] = stock;
        data["vendor"] = vendor;
    }

    auto activity_it = activity_data.find(id);
    if (activity_it != activity_data.end() && Activity::is_active(activity_it->second)) {
        data["activity"] = Activity::serialize(activity_it->second);
    }

    return data;
}

uint32_t EntityLedger::deserialize_entity(const Dictionary& data) {
    if (!data.has("id")) return EntityPool::INVALID_ID;

    uint32_t id = static_cast<uint32_t>(static_cast<int64_t>(data.get("id", static_cast<int64_t>(0))));
    int x = data.get("x", 0);
    int y = data.get("y", 0);
    int z = data.get("z", 0);

    entity_pool.create_entity_with_id(id, x, y, z, 0, 0);
    allegiance_data[id] = AllegianceData();

    Entity* e = entity_pool.get_entity(id);
    if (e) {
        e->next_turn_time = static_cast<float>(static_cast<double>(data.get("next_turn_time", 0.0)));
        e->condition_time =
            static_cast<float>(static_cast<double>(data["condition_time"]));
        e->condition_recovery_multiplier = static_cast<float>(
            static_cast<double>(data["condition_recovery_multiplier"]));
        e->faces_right = data["faces_right"];
    }

    if (data.has("anatomy")) {
        AnatomyData ad;
        Anatomy::deserialize(ad, data["anatomy"]);
        anatomy_data[id] = ad;
    }

    if (data.has("clothing")) {
        ClothingData cd;
        Clothing::deserialize(cd, data["clothing"]);
        clothing_data[id] = cd;
    }

    if (data.has("inventory")) {
        InventoryData idata;
        Inventory::deserialize(idata, data["inventory"]);
        inventory_data[id] = idata;
    }

    float max_blood = 100.0f;
    auto anatomy_it = anatomy_data.find(id);
    if (anatomy_it != anatomy_data.end()) {
        RaceDb* race_db = RaceDb::get_singleton();
        const RaceInfo* race = race_db
            ? race_db->get_race_info(anatomy_it->second.race_id)
            : nullptr;
        if (race) max_blood *= race->anatomy_scale;
    }
    if (data.has("health")) {
        Health::deserialize(health_data[id], data["health"], max_blood);
    } else {
        Health::init(health_data[id], max_blood);
    }
    if (anatomy_it != anatomy_data.end() &&
        Anatomy::has_lethal_failure(anatomy_it->second)) {
        Health::kill(health_data[id]);
    }

    if (data.has("stamina")) {
        Stamina::deserialize(stamina_data[id], data["stamina"]);
    }

    if (data.has("tiredness")) {
        Tiredness::deserialize(tiredness_data[id], data["tiredness"]);
    }

    if (data.has("effects")) {
        Effects::deserialize(effects_data[id], data["effects"]);
    }

    if (data.has("equipment")) {
        EquipmentData ed;
        Equipment::deserialize(ed, data["equipment"]);
        equipment_data[id] = ed;
    }

    CombatStateData combat_state;
    if (data.has("combat_state")) {
        CombatState::deserialize(combat_state, data["combat_state"]);
    }
    combat_state_data[id] = combat_state;

    PhysiologyData physiology;
    if (data.has("physiology")) {
        Physiology::deserialize(physiology, data["physiology"]);
    } else {
        Physiology::init(physiology);
    }
    const auto effects_it = effects_data.find(id);
    const float total_bleed = effects_it != effects_data.end()
        ? Effects::total_bleed(effects_it->second)
        : 0.0f;
    const float pain_floor = anatomy_it != anatomy_data.end()
        ? Anatomy::get_wound_pain_floor(
            anatomy_it->second,
            total_bleed)
        : CombatMath::bleeding_pain_floor(total_bleed);
    const PhysiologyUpdate physiology_update = Physiology::reconcile(
        physiology,
        Health::get_blood_percent(health_data[id]),
        pain_floor);
    physiology_data[id] = physiology;
    if (physiology_update.reached_zero) {
        Health::kill(health_data[id]);
    }

    if (data.has("locomotion")) {
        Locomotion::deserialize(locomotion_data[id], data["locomotion"]);
    }
    if (id == EntityPool::PLAYER_ID) {
        locomotion_data[id].speed = MovementTuning::PLAYER_BASE_SPEED;
    }
    if (physiology_data[id].downed) {
        LocomotionData* locomotion = try_get_locomotion(id);
        if (locomotion) {
            locomotion->movement_mode = MovementMode::PRONE;
            Locomotion::clear_path(*locomotion);
        }
    }

    if (data.has("ai")) {
        AIController::deserialize(ai_data[id], data["ai"]);
    }

    if (data.has("combat_style")) {
        combat_style[id] = data["combat_style"];
    }

    if (data.has("gender")) {
        gender[id] = data["gender"];
    }

    if (data.has("appearance")) {
        Appearance::deserialize(appearance_data[id], data["appearance"]);
    }

    if (data.has("name")) {
        entity_name[id] = data["name"];
    }

    if (data.has("friendship") || data.has("romance")) {
        int f = static_cast<int>(data.get("friendship", RelationshipTuning::FRIENDSHIP_INITIAL));
        int r = static_cast<int>(data.get("romance", RelationshipTuning::ROMANCE_INITIAL));
        friendship[id] = CLAMP(f, RelationshipTuning::MIN_VALUE, RelationshipTuning::MAX_VALUE);
        romance[id]    = CLAMP(r, RelationshipTuning::MIN_VALUE, RelationshipTuning::MAX_VALUE);
    }

    if (data.has("social")) {
        SocialMemoryData sd;
        SocialMemory::deserialize(sd, data["social"]);
        social_data[id] = sd;
    }

    if (data.has("social_profile")) {
        SocialProfileData sp;
        SocialProfile::deserialize(sp, data["social_profile"]);
        social_profiles[id] = sp;
    }

    find_sprite(id);

    if (data.has("allegiance")) {
        Allegiance::deserialize(allegiance_data[id], data["allegiance"]);
    }

    if (data.has("vendor")) {
        Dictionary vendor = data["vendor"];
        VendorState state;
        state.funds = static_cast<int>(vendor.get("funds", VendorState::DEFAULT_FUNDS));
        state.credit = static_cast<int>(vendor.get("credit", 0));
        if (state.credit < 0) state.credit = 0;
        Variant stock_var = vendor.get("stock", Dictionary());
        IdRegistry* reg = IdRegistry::get_singleton();
        if (reg && stock_var.get_type() == Variant::DICTIONARY) {
            Dictionary stock = stock_var;
            Array keys = stock.keys();
            for (int i = 0; i < keys.size(); i++) {
                String item_id = String(keys[i]);
                int amount = static_cast<int>(stock[keys[i]]);
                uint16_t id = reg->get_id(item_id);
                if (id != 0 && amount > 0) {
                    state.stock[id] += amount;
                }
            }
        }
        vendor_state[id] = state;
    }

    if (data.has("activity")) {
        Activity::deserialize(activity_data[id], data["activity"]);
    }

    return id;
}

int EntityLedger::get_social_cooldown(uint32_t id) const {
    auto it = social_data.find(id);
    if (it == social_data.end()) return 0;
    return it->second.cooldown_available_at;
}

void EntityLedger::set_social_cooldown(uint32_t id, int turn) {
    social_data[id].cooldown_available_at = turn;
}

String EntityLedger::get_social_state_json(uint32_t id) const {
    auto it = social_data.find(id);
    if (it == social_data.end()) return "";
    return it->second.conversation_state_json;
}

void EntityLedger::set_social_state_json(uint32_t id, const String& json) {
    social_data[id].conversation_state_json = json;
}

void EntityLedger::clear_social_state(uint32_t id) {
    auto it = social_data.find(id);
    if (it == social_data.end()) return;
    it->second.conversation_state_json = "";
}

#include "game_world.h"
#include "path/path_request.h"
#include "path/path_result.h"
#include "data/structure_db.h"
#include "data/tile_db.h"
#include "data/quest_db.h"
#include "data/body_part_db.h"
#include "components/action_resolver.h"
#include "components/combat_math.h"
#include "components/physiology.h"
#include "world_spawner.h"
#include "entity_lifecycle.h"
#include "world_save_serializer.h"
#include "core/id_registry.h"
#include "core/sprite_list.h"
#include "core/tag_registry.h"
#include "core/debug_flags.h"
#include "entities/entity_factory.h"
#include "world/traversal_rules.h"
#include "data/job_db.h"
#include "data/loot_set_db.h"
#include "components/locomotion.h"
#include "components/social_profile.h"
#include <godot_cpp/variant/utility_functions.hpp>
#include <godot_cpp/variant/vector3i.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <algorithm>
#include <utility>
#include <vector>

using namespace godot;

namespace {
constexpr int PLAYER_HIT_PAUSE_MSEC = 30;
}

void GameWorld::_bind_methods() {
    ClassDB::bind_method(D_METHOD("set_biome_noise", "noise"), &GameWorld::set_biome_noise);
    ClassDB::bind_method(D_METHOD("get_biome_noise"), &GameWorld::get_biome_noise);
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "biome_noise", PROPERTY_HINT_RESOURCE_TYPE, "FastNoiseLite"), "set_biome_noise", "get_biome_noise");

    ClassDB::bind_method(D_METHOD("set_world_seed", "seed"), &GameWorld::set_world_seed);
    ClassDB::bind_method(D_METHOD("get_world_seed"), &GameWorld::get_world_seed);
    ADD_PROPERTY(PropertyInfo(Variant::INT, "world_seed"), "set_world_seed", "get_world_seed");
    ClassDB::bind_method(D_METHOD("set_blank", "blank"), &GameWorld::set_blank);

    ClassDB::bind_static_method("GameWorld", D_METHOD("get_region_size"), &GameWorld::get_region_size);
    ClassDB::bind_static_method("GameWorld", D_METHOD("get_chunk_size"), &GameWorld::get_chunk_size);

    ClassDB::bind_static_method("GameWorld", D_METHOD("pack_coords", "x", "y"), &GameWorld::pack_coords);
    ClassDB::bind_static_method("GameWorld", D_METHOD("unpack_coords", "key"), &GameWorld::unpack_coords);

    ClassDB::bind_integer_constant(get_class_static(), "", "ROTATION_MASK", WorldCoords::ROTATION_MASK);
    ClassDB::bind_integer_constant(get_class_static(), "", "ORIENTATION_SHIFT", WorldCoords::ORIENTATION_SHIFT);
    ClassDB::bind_integer_constant(get_class_static(), "", "ID_MASK", WorldCoords::ID_MASK);

    ClassDB::bind_integer_constant(get_class_static(), "Rotation", "ROT_SOUTH", WorldCoords::ROT_SOUTH);
    ClassDB::bind_integer_constant(get_class_static(), "Rotation", "ROT_WEST", WorldCoords::ROT_WEST);
    ClassDB::bind_integer_constant(get_class_static(), "Rotation", "ROT_NORTH", WorldCoords::ROT_NORTH);
    ClassDB::bind_integer_constant(get_class_static(), "Rotation", "ROT_EAST", WorldCoords::ROT_EAST);

    BIND_ENUM_CONSTANT(INTENT_NONE);
    BIND_ENUM_CONSTANT(INTENT_MOVE);
    BIND_ENUM_CONSTANT(INTENT_ATTACK);
    BIND_ENUM_CONSTANT(INTENT_SMASH);
    BIND_ENUM_CONSTANT(INTENT_PICKUP);
    BIND_ENUM_CONSTANT(INTENT_CLOSE);
    BIND_ENUM_CONSTANT(INTENT_OPEN);
    BIND_ENUM_CONSTANT(INTENT_CHANGE_Z);

    ClassDB::bind_method(D_METHOD("setup_renderer"), &GameWorld::setup_renderer);
    ClassDB::bind_method(D_METHOD("set_debug_mode_enabled", "enabled"), &GameWorld::set_debug_mode_enabled);
    ClassDB::bind_method(D_METHOD("is_debug_mode_enabled"), &GameWorld::is_debug_mode_enabled);
    ClassDB::bind_method(D_METHOD("get_renderer"), &GameWorld::get_renderer);
    ClassDB::bind_method(D_METHOD("refresh_entity_sprites"), &GameWorld::refresh_entity_sprites);

    ClassDB::bind_method(D_METHOD("init_world_bubble", "player_pos", "is_square"), &GameWorld::init_world_bubble, DEFVAL(true));
    ClassDB::bind_method(D_METHOD("update_world_bubble", "playerPos"), &GameWorld::update_world_bubble);
    ClassDB::bind_method(D_METHOD("update_world_bubble_at_z", "playerPos", "z", "process_streaming"), &GameWorld::update_world_bubble_at_z, DEFVAL(true));
    ClassDB::bind_method(D_METHOD("update_world_view", "render_focus", "vision_origin", "process_streaming"), &GameWorld::update_world_view, DEFVAL(false));
    ClassDB::bind_method(D_METHOD("update_world_view_at_z", "render_focus", "vision_origin", "z", "process_streaming"), &GameWorld::update_world_view_at_z, DEFVAL(false));
    ClassDB::bind_method(D_METHOD("update_townsfolk", "calendar_turn", "is_day"), &GameWorld::update_townsfolk);
    ClassDB::bind_method(D_METHOD("set_screen_tiles", "offsets"), &GameWorld::set_screen_tiles);
    ClassDB::bind_method(D_METHOD("set_calendar_turn", "calendar_turn"), &GameWorld::set_calendar_turn);
    ClassDB::bind_method(D_METHOD("get_entity_schedule_tags", "entity_id"), &GameWorld::get_entity_schedule_tags);
    ClassDB::bind_method(D_METHOD("get_region_chunk_ids", "regionPos"), &GameWorld::get_region_chunk_ids);
    ClassDB::bind_method(D_METHOD("get_start_chunk"), &GameWorld::get_start_chunk);
    ClassDB::bind_method(D_METHOD("get_region_chunks", "regionPos"), &GameWorld::get_region_chunks);
    ClassDB::bind_method(D_METHOD("get_built_regions"), &GameWorld::get_built_regions);
    ClassDB::bind_method(D_METHOD("get_world_map"), &GameWorld::get_world_map);

    ClassDB::bind_method(D_METHOD("place_tile", "x", "y", "tile_id", "layer"), &GameWorld::place_tile, DEFVAL(LAYER_TILE));
    ClassDB::bind_method(D_METHOD("get_tile_at", "x", "y", "layer"), &GameWorld::get_tile_at, DEFVAL(LAYER_TILE));
    ClassDB::bind_method(D_METHOD("get_cell", "x", "y"), &GameWorld::get_cell);
    ClassDB::bind_method(D_METHOD("set_cell", "x", "y", "packed"), &GameWorld::set_cell);
    ClassDB::bind_method(D_METHOD("clear_object", "x", "y"), &GameWorld::clear_object);
    ClassDB::bind_method(D_METHOD("get_furniture_loot", "area", "loot_set"), &GameWorld::get_furniture_loot);
    ClassDB::bind_method(D_METHOD("fill_tiles", "x", "y", "tile_id", "player_pos", "mask", "invert_mask", "contiguous", "layer"), &GameWorld::fill_tiles, DEFVAL(Rect2i()), DEFVAL(false), DEFVAL(true), DEFVAL(LAYER_TILE));
    ClassDB::bind_method(D_METHOD("clear_cache", "layer"), &GameWorld::clear_cache, DEFVAL(LAYER_TILE));
    ClassDB::bind_method(D_METHOD("clear_all_caches"), &GameWorld::clear_all_caches);
    ClassDB::bind_method(D_METHOD("get_ore_debug_info", "x", "y", "z"), &GameWorld::get_ore_debug_info);
    ClassDB::bind_method(D_METHOD("get_ore_candidates_for_chunk", "chunk_x", "chunk_y"), &GameWorld::get_ore_candidates_for_chunk);
    ClassDB::bind_method(D_METHOD("get_tile_id_cache", "layer"), &GameWorld::get_tile_id_cache, DEFVAL(LAYER_TILE));
    ClassDB::bind_method(D_METHOD("set_tile_id_cache", "cache", "layer"), &GameWorld::set_tile_id_cache, DEFVAL(LAYER_TILE));
    ClassDB::bind_method(D_METHOD("merge_tile_id_cache", "cache", "layer"), &GameWorld::merge_tile_id_cache, DEFVAL(LAYER_TILE));
    ClassDB::bind_method(D_METHOD("get_seen_cells"), &GameWorld::get_seen_cells);
    ClassDB::bind_method(D_METHOD("get_seen_cells_at_z", "z"), &GameWorld::get_seen_cells_at_z);
    ClassDB::bind_method(D_METHOD("set_seen_cells", "seen"), &GameWorld::set_seen_cells);
    ClassDB::bind_method(D_METHOD("set_active_z", "z"), &GameWorld::set_active_z);
    ClassDB::bind_method(D_METHOD("get_active_z"), &GameWorld::get_active_z);
    ClassDB::bind_method(D_METHOD("set_player_minimum_light_radius", "radius"), &GameWorld::set_player_minimum_light_radius);
    ClassDB::bind_method(D_METHOD("get_player_minimum_light_radius"), &GameWorld::get_player_minimum_light_radius);
    ClassDB::bind_method(D_METHOD("set_sky_light", "strength", "sight_range"), &GameWorld::set_sky_light);
    ClassDB::bind_method(D_METHOD("invalidate_tile_cache", "world_x", "world_y", "layer"), &GameWorld::invalidate_tile_cache, DEFVAL(LAYER_TILE));
    ClassDB::bind_method(D_METHOD("invalidate_region_cache", "rect", "layer"), &GameWorld::invalidate_region_cache, DEFVAL(LAYER_TILE));
    ClassDB::bind_method(D_METHOD("get_tile_metadata", "pos"), &GameWorld::get_tile_metadata);
    ClassDB::bind_method(D_METHOD("set_tile_metadata", "pos", "data"), &GameWorld::set_tile_metadata);
    ClassDB::bind_method(D_METHOD("clear_tile_metadata", "pos"), &GameWorld::clear_tile_metadata);

    BIND_ENUM_CONSTANT(LAYER_TILE);
    BIND_ENUM_CONSTANT(LAYER_INDICATOR);
    BIND_ENUM_CONSTANT(LAYER_MAX);

    ClassDB::bind_method(D_METHOD("add_entity_inventory_item", "entity_id", "item_id", "amount"), &GameWorld::add_entity_inventory_item);
    ClassDB::bind_method(D_METHOD("remove_entity_inventory_item", "entity_id", "item_id", "amount"), &GameWorld::remove_entity_inventory_item);
    ClassDB::bind_method(D_METHOD("get_entity_inventory_item_amount", "entity_id", "item_id"), &GameWorld::get_entity_inventory_item_amount);
    ClassDB::bind_method(D_METHOD("get_entity_inventory", "entity_id"), &GameWorld::get_entity_inventory);
    ClassDB::bind_method(D_METHOD("get_entity_equipment", "entity_id"), &GameWorld::get_entity_equipment);
    ClassDB::bind_method(D_METHOD("get_entity_inventory_weight", "entity_id"), &GameWorld::get_entity_inventory_weight);

    ClassDB::bind_method(D_METHOD("begin_trade", "vendor_id"), &GameWorld::begin_trade);
    ClassDB::bind_method(D_METHOD("end_trade"), &GameWorld::end_trade);
    ClassDB::bind_method(D_METHOD("trade_add_player_item", "item_id", "amount"), &GameWorld::trade_add_player_item);
    ClassDB::bind_method(D_METHOD("trade_add_vendor_item", "item_id", "amount"), &GameWorld::trade_add_vendor_item);
    ClassDB::bind_method(D_METHOD("trade_remove_player_item", "item_id", "amount"), &GameWorld::trade_remove_player_item);
    ClassDB::bind_method(D_METHOD("trade_remove_vendor_item", "item_id", "amount"), &GameWorld::trade_remove_vendor_item);
    ClassDB::bind_method(D_METHOD("trade_get_summary"), &GameWorld::trade_get_summary);
    ClassDB::bind_method(D_METHOD("trade_can_accept"), &GameWorld::trade_can_accept);
    ClassDB::bind_method(D_METHOD("trade_accept"), &GameWorld::trade_accept);
    ClassDB::bind_method(D_METHOD("trade_get_item_value", "item_id", "amount", "selling_to_vendor"), &GameWorld::trade_get_item_value);

    ClassDB::bind_method(D_METHOD("drop_item", "pos", "item_id", "amount"), &GameWorld::drop_item);
    ClassDB::bind_method(D_METHOD("remove_ground_item", "pos", "item_id", "amount"), &GameWorld::remove_ground_item);
    ClassDB::bind_method(D_METHOD("get_items_at", "pos"), &GameWorld::get_items_at);
    ClassDB::bind_method(D_METHOD("pickup_item_specific", "pos", "item_id", "amount", "entity_id"), &GameWorld::pickup_item_specific);
    ClassDB::bind_method(D_METHOD("has_item", "pos"), &GameWorld::has_item);

    ClassDB::bind_method(D_METHOD("is_cell_seen", "pos"), &GameWorld::is_cell_seen);
    ClassDB::bind_method(D_METHOD("inspect_cell", "pos"), &GameWorld::inspect_cell);
    ClassDB::bind_method(D_METHOD("has_entity_at_cell", "x", "y"), &GameWorld::has_entity_at_cell);
    ClassDB::bind_method(D_METHOD("request_player_path", "start", "goal"), &GameWorld::request_player_path);
    ClassDB::bind_method(D_METHOD("find_path", "start", "goal"), &GameWorld::find_path);

    ClassDB::bind_method(D_METHOD("get_save_data"), &GameWorld::get_save_data);
    ClassDB::bind_method(D_METHOD("load_save_data", "data"), &GameWorld::load_save_data);

    ClassDB::bind_method(D_METHOD("spawn_entity", "x", "y", "race_id"), &GameWorld::spawn_entity);
    ClassDB::bind_method(D_METHOD("spawn_entity_with_job", "x", "y", "race_id", "job_id"), &GameWorld::spawn_entity_with_job);
    ClassDB::bind_method(D_METHOD("despawn_entity", "entity_id"), &GameWorld::despawn_entity);

    ClassDB::bind_method(D_METHOD("get_entity_anatomy", "entity_id"), &GameWorld::get_entity_anatomy);
    ClassDB::bind_method(D_METHOD("get_entity_condition_status", "entity_id"), &GameWorld::get_entity_condition_status);
    ClassDB::bind_method(D_METHOD("get_entity_health_status", "entity_id"), &GameWorld::get_entity_health_status);
    ClassDB::bind_method(D_METHOD("get_entity_gender", "entity_id"), &GameWorld::get_entity_gender);
    ClassDB::bind_method(D_METHOD("entity_has_sapient", "entity_id"), &GameWorld::entity_has_sapient);
    ClassDB::bind_method(D_METHOD("get_entity_friendship", "entity_id"), &GameWorld::get_entity_friendship);
    ClassDB::bind_method(D_METHOD("get_entity_romance", "entity_id"), &GameWorld::get_entity_romance);
    ClassDB::bind_method(D_METHOD("set_entity_friendship", "entity_id", "value"), &GameWorld::set_entity_friendship);
    ClassDB::bind_method(D_METHOD("set_entity_romance", "entity_id", "value"), &GameWorld::set_entity_romance);
    ClassDB::bind_method(D_METHOD("get_entity_social_cooldown", "entity_id"), &GameWorld::get_entity_social_cooldown);
    ClassDB::bind_method(D_METHOD("set_entity_social_cooldown", "entity_id", "turn"), &GameWorld::set_entity_social_cooldown);
    ClassDB::bind_method(D_METHOD("get_entity_social_state", "entity_id"), &GameWorld::get_entity_social_state);
    ClassDB::bind_method(D_METHOD("set_entity_social_state", "entity_id", "state"), &GameWorld::set_entity_social_state);
    ClassDB::bind_method(D_METHOD("clear_entity_social_state", "entity_id"), &GameWorld::clear_entity_social_state);
    ClassDB::bind_method(D_METHOD("get_entity_name", "entity_id"), &GameWorld::get_entity_name);
    ClassDB::bind_method(D_METHOD("get_entity_clothing", "entity_id"), &GameWorld::get_entity_clothing);
    ClassDB::bind_method(D_METHOD("get_entity_anatomy_part_name", "entity_id", "part_index"), &GameWorld::get_entity_anatomy_part_name);
    ClassDB::bind_method(D_METHOD("equip_entity_clothing", "entity_id", "part_index", "item_id", "layer"), &GameWorld::equip_entity_clothing);
    ClassDB::bind_method(D_METHOD("unequip_entity_clothing", "entity_id", "item_id"), &GameWorld::unequip_entity_clothing);
    ClassDB::bind_method(D_METHOD("equip_entity_clothing_by_string", "entity_id", "item_id"), &GameWorld::equip_entity_clothing_by_string);
    ClassDB::bind_method(D_METHOD("unequip_entity_clothing_by_string", "entity_id", "item_id"), &GameWorld::unequip_entity_clothing_by_string);
    ClassDB::bind_method(D_METHOD("wield_entity_weapon", "entity_id", "slot_name", "item_id"), &GameWorld::wield_entity_weapon);
    ClassDB::bind_method(D_METHOD("unwield_entity_weapon", "entity_id", "slot_name"), &GameWorld::unwield_entity_weapon);
    ClassDB::bind_method(D_METHOD("wield_entity_weapon_by_string", "entity_id", "item_id"), &GameWorld::wield_entity_weapon_by_string);
    ClassDB::bind_method(
        D_METHOD("get_player_crafting_status", "recipe_id", "context"),
        &GameWorld::get_player_crafting_status,
        DEFVAL(Dictionary()));
    ClassDB::bind_method(
        D_METHOD("start_player_crafting", "recipe_id", "context"),
        &GameWorld::start_player_crafting,
        DEFVAL(Dictionary()));
    ClassDB::bind_method(D_METHOD("start_player_wait", "seconds"), &GameWorld::start_player_wait);
    ClassDB::bind_method(D_METHOD("start_player_sleep"), &GameWorld::start_player_sleep);
    ClassDB::bind_method(D_METHOD("start_player_tending", "item_id"), &GameWorld::start_player_tending);
    ClassDB::bind_method(D_METHOD("get_player_tending_status", "item_id"), &GameWorld::get_player_tending_status);
    ClassDB::bind_method(D_METHOD("get_bleed_out_time", "entity_id"), &GameWorld::get_bleed_out_time);
    ClassDB::bind_method(D_METHOD("process_player_activity_batch"), &GameWorld::process_player_activity_batch);
    ClassDB::bind_method(D_METHOD("request_player_activity_cancel"), &GameWorld::request_player_activity_cancel);
    ClassDB::bind_method(D_METHOD("request_activity_interruption", "interruption_id", "source_entity"), &GameWorld::request_activity_interruption, DEFVAL(-1));
    ClassDB::bind_method(D_METHOD("resolve_player_activity_interruption", "resolution"), &GameWorld::resolve_player_activity_interruption);
    ClassDB::bind_method(D_METHOD("get_player_activity"), &GameWorld::get_player_activity);
    ClassDB::bind_method(D_METHOD("has_player_activity"), &GameWorld::has_player_activity);
    ClassDB::bind_method(D_METHOD("is_player_step_running"), &GameWorld::is_player_step_running);
    ClassDB::bind_method(D_METHOD("advance_player_step", "seconds"), &GameWorld::advance_player_step);
    ClassDB::bind_method(D_METHOD("get_visible_threat"), &GameWorld::get_visible_threat);
    ClassDB::bind_method(D_METHOD("notice_new_threats"), &GameWorld::notice_new_threats);
    ClassDB::bind_method(D_METHOD("restore_player_activity"), &GameWorld::restore_player_activity);
    ClassDB::bind_method(D_METHOD("submit_player_drop", "item_id", "amount"), &GameWorld::submit_player_drop);
    ClassDB::bind_method(D_METHOD("submit_player_wield", "item_id"), &GameWorld::submit_player_wield);
    ClassDB::bind_method(D_METHOD("submit_player_unwield", "slot_name"), &GameWorld::submit_player_unwield);
    ClassDB::bind_method(D_METHOD("submit_player_wear", "item_id"), &GameWorld::submit_player_wear);
    ClassDB::bind_method(D_METHOD("submit_player_remove_clothing", "item_id"), &GameWorld::submit_player_remove_clothing);

    ClassDB::bind_method(D_METHOD("get_entity_health", "entity_id"), &GameWorld::get_entity_health);
    ClassDB::bind_method(D_METHOD("get_player_health"), &GameWorld::get_player_health);

    ClassDB::bind_method(D_METHOD("get_entity_stamina", "entity_id"), &GameWorld::get_entity_stamina);
    ClassDB::bind_method(D_METHOD("get_player_stamina"), &GameWorld::get_player_stamina);

    ClassDB::bind_method(D_METHOD("get_entity_effects", "entity_id"), &GameWorld::get_entity_effects);
    ClassDB::bind_method(D_METHOD("get_player_effects"), &GameWorld::get_player_effects);
    ClassDB::bind_method(D_METHOD("get_entity_social_profile", "entity_id"), &GameWorld::get_entity_social_profile);
    ClassDB::bind_method(D_METHOD("get_entity_active_poi_tags", "entity_id"), &GameWorld::get_entity_active_poi_tags);
    ClassDB::bind_method(D_METHOD("is_entity_asleep", "entity_id"), &GameWorld::is_entity_asleep);

    ClassDB::bind_method(D_METHOD("add_overlay", "x", "y", "atlas_x", "atlas_y", "color", "lifetime", "always_visible"), &GameWorld::add_overlay, DEFVAL(-1.0f), DEFVAL(false));
    ClassDB::bind_method(D_METHOD("remove_overlay", "x", "y"), &GameWorld::remove_overlay);
    ClassDB::bind_method(D_METHOD("clear_overlays"), &GameWorld::clear_overlays);

    ClassDB::bind_method(D_METHOD("generate_quest_offers", "giver_entity_id", "count"), &GameWorld::generate_quest_offers, DEFVAL(1));
    ClassDB::bind_method(D_METHOD("generate_quest_offer", "giver_entity_id", "kind"), &GameWorld::generate_quest_offer);
    ClassDB::bind_method(D_METHOD("generate_story_quest_offer", "giver_entity_id", "kind"), &GameWorld::generate_story_quest_offer);
    ClassDB::bind_method(D_METHOD("accept_quest", "quest_id"), &GameWorld::accept_quest);
    ClassDB::bind_method(D_METHOD("decline_quest", "quest_id"), &GameWorld::decline_quest);
    ClassDB::bind_method(D_METHOD("can_complete_quest", "quest_id"), &GameWorld::can_complete_quest);
    ClassDB::bind_method(D_METHOD("complete_quest", "quest_id"), &GameWorld::complete_quest);
    ClassDB::bind_method(D_METHOD("get_quest_offers_for_giver", "giver_entity_id"), &GameWorld::get_quest_offers_for_giver);
    ClassDB::bind_method(D_METHOD("get_active_quests"), &GameWorld::get_active_quests);
    ClassDB::bind_method(D_METHOD("get_completed_quests"), &GameWorld::get_completed_quests);
    ClassDB::bind_method(D_METHOD("get_offered_quests"), &GameWorld::get_offered_quests);
    ClassDB::bind_method(D_METHOD("get_quest", "quest_id"), &GameWorld::get_quest);
    ClassDB::bind_method(D_METHOD("is_quest_active", "quest_id"), &GameWorld::is_quest_active);
    ClassDB::bind_method(D_METHOD("is_quest_completed", "quest_id"), &GameWorld::is_quest_completed);
    ClassDB::bind_method(D_METHOD("is_quest_failed", "quest_ref", "giver_entity_id"), &GameWorld::is_quest_failed);
    ClassDB::bind_method(D_METHOD("can_offer_quest", "giver_entity_id", "kind"), &GameWorld::can_offer_quest);

    ADD_SIGNAL(MethodInfo("quest_updated",
        PropertyInfo(Variant::STRING, "quest_id")));

    ClassDB::bind_method(D_METHOD("spawn_player", "x", "y", "race_id"), &GameWorld::spawn_player);
    ClassDB::bind_method(D_METHOD("get_entity_position", "entity_id"), &GameWorld::get_entity_position);
    ClassDB::bind_method(D_METHOD("get_entity_z", "entity_id"), &GameWorld::get_entity_z);
    ClassDB::bind_method(D_METHOD("get_entity_chunk", "entity_id"), &GameWorld::get_entity_chunk);
    ClassDB::bind_method(D_METHOD("get_player_position"), &GameWorld::get_player_position);
    ClassDB::bind_method(D_METHOD("get_player_z"), &GameWorld::get_player_z);
    ClassDB::bind_method(D_METHOD("get_player_chunk"), &GameWorld::get_player_chunk);
    ClassDB::bind_method(D_METHOD("get_known_chunks", "region"), &GameWorld::get_known_chunks);
    ClassDB::bind_method(D_METHOD("is_chunk_known", "chunk"), &GameWorld::is_chunk_known);
    ClassDB::bind_method(D_METHOD("get_known_sites"), &GameWorld::get_known_sites);
    ClassDB::bind_method(D_METHOD("teleport_player_to_cell", "cell_pos"), &GameWorld::teleport_player_to_cell);
    ClassDB::bind_method(D_METHOD("teleport_player_to_chunk", "chunk_pos"), &GameWorld::teleport_player_to_chunk);
    ClassDB::bind_method(D_METHOD("would_player_move_fall", "target_x", "target_y"), &GameWorld::would_player_move_fall);
    ClassDB::bind_method(D_METHOD("submit_player_intent", "intent_type", "target_x", "target_y", "param"), &GameWorld::submit_player_intent);
    ClassDB::bind_method(D_METHOD("submit_player_targeted_attack", "target_id", "attack_id", "body_part_index"), &GameWorld::submit_player_targeted_attack);
    ClassDB::bind_method(D_METHOD("get_player_movement_mode"), &GameWorld::get_player_movement_mode);
    ClassDB::bind_method(D_METHOD("set_player_movement_mode", "mode_id"), &GameWorld::set_player_movement_mode);
    ClassDB::bind_method(D_METHOD("toggle_player_run"), &GameWorld::toggle_player_run);
    ClassDB::bind_method(D_METHOD("get_player_movement_mode_options"), &GameWorld::get_player_movement_mode_options);
    ClassDB::bind_method(D_METHOD("get_entity_effective_movement_speed", "entity_id"), &GameWorld::get_entity_effective_movement_speed);
    ClassDB::bind_method(D_METHOD("can_change_z", "entity_id", "delta"), &GameWorld::can_change_z);
    ClassDB::bind_method(D_METHOD("submit_player_change_z", "delta"), &GameWorld::submit_player_change_z);
    ClassDB::bind_method(D_METHOD("is_entity_hostile_to", "entity_id", "target_id"), &GameWorld::is_entity_hostile_to);
    ClassDB::bind_method(D_METHOD("is_entity_hostile_to_player", "entity_id"), &GameWorld::is_entity_hostile_to_player);
    ClassDB::bind_method(D_METHOD("can_interact_with_entity", "entity_id"), &GameWorld::can_interact_with_entity);
    ClassDB::bind_method(D_METHOD("set_entity_relation", "entity_id", "target_id", "relation"), &GameWorld::set_entity_relation);
    ClassDB::bind_method(D_METHOD("get_entity_relation", "entity_id", "target_id"), &GameWorld::get_entity_relation);
    ClassDB::bind_method(D_METHOD("start_follow", "entity_id"), &GameWorld::start_follow);
    ClassDB::bind_method(D_METHOD("set_entity_behavior", "entity_id", "state", "target_id"), &GameWorld::set_entity_behavior, DEFVAL(-1));
    ClassDB::bind_method(D_METHOD("get_entity_behavior_state", "entity_id"), &GameWorld::get_entity_behavior_state);
    ClassDB::bind_method(D_METHOD("get_entity_behavior_target", "entity_id"), &GameWorld::get_entity_behavior_target);
    ClassDB::bind_method(D_METHOD("get_player_attack_options", "target_id"), &GameWorld::get_player_attack_options);
    ClassDB::bind_method(D_METHOD("get_entity_targetable_body_parts", "entity_id"), &GameWorld::get_entity_targetable_body_parts);
    ClassDB::bind_method(
        D_METHOD("get_player_targetable_body_parts", "target_id", "attack_id"),
        &GameWorld::get_player_targetable_body_parts);

    ADD_SIGNAL(MethodInfo("entity_moved",
        PropertyInfo(Variant::INT, "entity_id"),
        PropertyInfo(Variant::VECTOR2I, "new_pos"),
        PropertyInfo(Variant::VECTOR2I, "new_chunk")));
    ADD_SIGNAL(MethodInfo("map_revealed",
        PropertyInfo(Variant::ARRAY, "regions")));
    ADD_SIGNAL(MethodInfo("entity_died",
        PropertyInfo(Variant::INT, "entity_id"),
        PropertyInfo(Variant::STRING, "cause")));
    ADD_SIGNAL(MethodInfo("player_turn_ready",
        PropertyInfo(Variant::INT, "entity_id")));
    ADD_SIGNAL(MethodInfo("player_action_resolved",
        PropertyInfo(Variant::INT, "entity_id"),
        PropertyInfo(Variant::FLOAT, "cost"),
        PropertyInfo(Variant::FLOAT, "next_turn_time")));
    ADD_SIGNAL(MethodInfo("player_hit_paused",
        PropertyInfo(Variant::INT, "usec")));
    ADD_SIGNAL(MethodInfo("player_step_started"));
    ADD_SIGNAL(MethodInfo("player_step_advanced",
        PropertyInfo(Variant::FLOAT, "elapsed")));
    ADD_SIGNAL(MethodInfo("player_action_failed",
        PropertyInfo(Variant::STRING, "failure_id")));
    ADD_SIGNAL(MethodInfo("player_movement_mode_changed",
        PropertyInfo(Variant::STRING, "mode_id"),
        PropertyInfo(Variant::STRING, "reason")));
    ADD_SIGNAL(MethodInfo("combat_event",
        PropertyInfo(Variant::INT, "attacker_id"),
        PropertyInfo(Variant::INT, "defender_id"),
        PropertyInfo(Variant::FLOAT, "damage"),
        PropertyInfo(Variant::STRING, "result"),
        PropertyInfo(Variant::STRING, "verb"),
        PropertyInfo(Variant::STRING, "part")));
    ADD_SIGNAL(MethodInfo("player_died",
        PropertyInfo(Variant::STRING, "cause")));
    ADD_SIGNAL(MethodInfo("smash_event",
        PropertyInfo(Variant::INT, "entity_id"),
        PropertyInfo(Variant::STRING, "tile_id"),
        PropertyInfo(Variant::STRING, "result")));
    ADD_SIGNAL(MethodInfo("effect_event",
        PropertyInfo(Variant::INT, "entity_id"),
        PropertyInfo(Variant::STRING, "effect_type"),
        PropertyInfo(Variant::STRING, "note"),
        PropertyInfo(Variant::STRING, "part")));
    ADD_SIGNAL(MethodInfo("interact_event",
        PropertyInfo(Variant::INT, "entity_id"),
        PropertyInfo(Variant::INT, "target_id")));
    ADD_SIGNAL(MethodInfo("player_activity_started",
        PropertyInfo(Variant::DICTIONARY, "activity")));
    ADD_SIGNAL(MethodInfo("player_activity_checkpoint",
        PropertyInfo(Variant::DICTIONARY, "activity")));
    ADD_SIGNAL(MethodInfo("player_activity_interrupted",
        PropertyInfo(Variant::DICTIONARY, "activity")));
    ADD_SIGNAL(MethodInfo("player_activity_completed",
        PropertyInfo(Variant::DICTIONARY, "activity")));
    ADD_SIGNAL(MethodInfo("player_activity_cancelled",
        PropertyInfo(Variant::DICTIONARY, "activity")));
}

GameWorld::GameWorld() {
    generator = std::make_unique<WorldGenerator>();
    pathfinder = std::make_unique<AStarGridPathfinder>();
    quest_tracker = std::make_unique<QuestTracker>();
    bubble.set_entity_pool(&entity_ledger.get_entity_pool());
    bubble.set_entity_ledger(&entity_ledger);
    trade_system.configure(&entity_ledger, &world_seed);

    quest_tracker->configure(&entity_ledger, QuestDb::get_singleton(), player_entity_id, &world_seed, generator.get());
    quest_tracker->set_emit_callback(&GameWorld::_quest_updated_trampoline, this);

    SimulationDirectorDeps deps;
    deps.ledger = &entity_ledger;
    deps.tracker = &entity_tracker;
    deps.bubble = &bubble;
    deps.pathfinder = pathfinder.get();
    deps.scheduler = &turn_scheduler;
    deps.sink = static_cast<ISimulationEventSink*>(this);
    deps.event_listener = quest_tracker.get();
    deps.poi_registry = &poi_registry;
    deps.travellers = &travellers;
    deps.player_entity_id = player_entity_id;
    deps.world_seed = &world_seed;
    sim_director.configure(deps);
    travellers.configure(
        &bubble,
        &entity_ledger,
        &entity_tracker,
        &turn_scheduler,
        &poi_registry,
        pathfinder.get(),
        generator.get(),
        &world_seed
    );
}

void GameWorld::_quest_updated_trampoline(void* userdata, const String& quest_id) {
    if (!userdata) return;
    GameWorld* self = static_cast<GameWorld*>(userdata);
    if (self->is_inside_tree()) {
        self->emit_signal("quest_updated", quest_id);
    }
}

GameWorld::~GameWorld() = default;

void GameWorld::setup_renderer() {
    if (renderer) return;
    renderer = memnew(FastTileMap);
    renderer->set_name("Renderer");
    add_child(renderer);

    bubble.set_tile_source([this](int x, int y, int z) {
        return blank ? TileCell{} : generator->get_cell(x, y, z, world_seed);
    });
    bubble.set_entity_mark_source([this](uint32_t entity_id) {
        return debug_npc_mark(entity_id);
    });
    renderer->set_bubble(&bubble);
    renderer->set_occlusion_enabled(!DebugFlags::is_debug_mode_enabled());
}

void GameWorld::set_debug_mode_enabled(bool p_enabled) {
    DebugFlags::set_debug_mode_enabled(p_enabled);
    if (renderer) {
        renderer->set_occlusion_enabled(!p_enabled);
    }
}

bool GameWorld::is_debug_mode_enabled() const {
    return DebugFlags::is_debug_mode_enabled();
}

void GameWorld::set_biome_noise(const Ref<FastNoiseLite>& noise) {
    biome_noise = noise;
    if (biome_noise.is_valid()) {
        biome_noise->set_seed(world_seed);
    }
}

Ref<FastNoiseLite> GameWorld::get_biome_noise() const {
    return biome_noise;
}

void GameWorld::set_world_seed(int seed) {
    world_seed = seed;
    if (renderer) {
        renderer->set_world_seed(seed);
    }
    if (biome_noise.is_valid()) {
        biome_noise->set_seed(seed);
    }
    if (generator) {
        generator->set_world_seed(seed);
    }
}

int GameWorld::get_world_seed() const {
    return world_seed;
}

void GameWorld::init_world_bubble(const Vector2i& player_pos, bool is_square) {
    travellers.clear();
    poi_registry.clear();
    bubble.clear_all_caches();
    bubble.clear_active_area();
    const Entity* player = entity_ledger.get_entity_pool().get_entity(player_entity_id);
    bubble.set_active_z(player ? player->z : 0);
    if (renderer) {
        const int render_radius = renderer->get_world_bubble_radius();
        bubble.set_active_radius(render_radius);
        bubble.set_player_vision_radius(render_radius);
        renderer->init_world_bubble(player_pos, is_square);
    }
}

void GameWorld::update_world_bubble(const Vector2i& playerPos) {
    const Entity* player = entity_ledger.get_entity_pool().get_entity(player_entity_id);
    bubble.set_active_z(player ? player->z : 0);
    update_world_view_at_z(playerPos, playerPos, bubble.get_active_z(), true);
}

void GameWorld::update_world_bubble_at_z(const Vector2i& playerPos, int z, bool process_streaming) {
    update_world_view_at_z(playerPos, playerPos, z, process_streaming);
}

void GameWorld::update_world_view(const Vector2i& render_focus, const Vector2i& vision_origin, bool process_streaming) {
    const Entity* player = entity_ledger.get_entity_pool().get_entity(player_entity_id);
    bubble.set_active_z(player ? player->z : 0);
    update_world_view_at_z(render_focus, vision_origin, bubble.get_active_z(), process_streaming);
}

// Returns where the view is seen from.
Vector2i GameWorld::refresh_visibility(const Vector2i& render_focus, const Vector2i& vision_origin) {
    const bool occlusion_enabled = renderer->is_occlusion_enabled();
    const Vector2i visibility_origin = occlusion_enabled ? vision_origin : render_focus;
    const std::vector<uint64_t> offset_keys = occlusion_enabled
        ? bubble.get_player_vision_area(vision_origin).offset_keys()
        : renderer->get_render_offset_keys();
    bubble.update_lighting(visibility_origin, offset_keys, occlusion_enabled, &entity_ledger);
    bubble.update_visibility(visibility_origin, offset_keys, occlusion_enabled);
    return visibility_origin;
}

void GameWorld::update_world_view_at_z(const Vector2i& render_focus, const Vector2i& vision_origin, int z, bool process_streaming) {
    bubble.set_active_z(z);
    if (renderer) {
        const Vector2i visibility_origin = refresh_visibility(render_focus, vision_origin);
        if (process_streaming) {
            sync_entity_streaming(vision_origin);
        } else {
            bubble.consume_newly_seen_cells();
        }
        renderer->update_visuals(render_focus, visibility_origin);
        return;
    }
    if (process_streaming) {
        sync_entity_streaming(vision_origin);
    } else {
        bubble.consume_newly_seen_cells();
    }
}

void GameWorld::place_tile(int x, int y, const String& tile_id, BubbleLayer p_layer) {
    bubble.place_tile(x, y, tile_id, (WorldBubble::Layer)p_layer);
}

String GameWorld::get_tile_at(int x, int y, BubbleLayer p_layer) const {
    return bubble.get_tile_at(x, y, (WorldBubble::Layer)p_layer);
}

int64_t GameWorld::get_cell(int x, int y) const {
    return bubble.get_cell(x, y).pack();
}

void GameWorld::set_cell(int x, int y, int64_t p_packed) {
    bubble.set_cell(x, y, TileCell::unpack(p_packed));
}

void GameWorld::clear_object(int x, int y) {
    bubble.set_cell(x, y, TileCell{bubble.query_cell(x, y).ground});
}

Dictionary GameWorld::get_furniture_loot(const Rect2i& p_area, const String& p_loot_set) {
    Dictionary found;
    const LootSetDb* loot_sets = LootSetDb::get_singleton();
    const IdRegistry* registry = IdRegistry::get_singleton();
    if (!loot_sets || !registry) return found;
    for (int y = p_area.position.y; y < p_area.get_end().y; y++) {
        for (int x = p_area.position.x; x < p_area.get_end().x; x++) {
            const uint16_t object = bubble.query_cell(x, y).object;
            const uint16_t table = object != 0 ? loot_sets->get_loot_table(String(), p_loot_set, object) : 0;
            if (table != 0) found[Vector2i(x, y)] = registry->get_string(table);
        }
    }
    return found;
}

void GameWorld::fill_tiles(int x, int y, const String& tile_id, const Vector2i& player_pos, const Rect2i& mask, bool invert_mask, bool contiguous, BubbleLayer p_layer) {
    bubble.fill_tiles(x, y, tile_id, player_pos, mask, invert_mask, contiguous, (WorldBubble::Layer)p_layer);
}

void GameWorld::clear_cache(BubbleLayer p_layer) {
    bubble.clear_cache((WorldBubble::Layer)p_layer);
}

void GameWorld::clear_all_caches() {
    bubble.clear_all_caches();
    if (generator) generator->invalidate_cache();
}

Dictionary GameWorld::get_ore_debug_info(int x, int y, int z) {
    if (!generator) return Dictionary();
    Dictionary result = generator->get_ore_debug_info(x, y, z, world_seed);
    if (renderer && static_cast<bool>(result.get("present", false))) {
        IdRegistry* registry = IdRegistry::get_singleton();
        const String actual_tile = registry ? registry->get_string(bubble.query_tile_id_at_z(x, y, z)) : String();
        if (actual_tile != String(result.get("mineral_tile", ""))) {
            result["present"] = false;
            result["blocked_by"] = actual_tile;
        }
    }
    return result;
}

Array GameWorld::get_ore_candidates_for_chunk(int chunk_x, int chunk_y) {
    return generator ? generator->get_ore_candidates_for_chunk(chunk_x, chunk_y, world_seed) : Array();
}

Dictionary GameWorld::get_tile_id_cache(BubbleLayer p_layer) const {
    return bubble.get_tile_id_cache((WorldBubble::Layer)p_layer);
}

void GameWorld::set_tile_id_cache(const Dictionary& p_cache, BubbleLayer p_layer) {
    bubble.set_tile_id_cache(p_cache, (WorldBubble::Layer)p_layer);
}

void GameWorld::merge_tile_id_cache(const Dictionary& p_cache, BubbleLayer p_layer) {
    bubble.merge_tile_id_cache(p_cache, (WorldBubble::Layer)p_layer);
}

Array GameWorld::get_seen_cells() const {
    return bubble.get_seen_cells();
}

Array GameWorld::get_seen_cells_at_z(int z) const {
    return bubble.get_seen_cells_at_z(z);
}

void GameWorld::set_seen_cells(const Array& p_seen) {
    bubble.set_seen_cells(p_seen);
}

void GameWorld::set_active_z(int z) {
    bubble.set_active_z(z);
}

int GameWorld::get_active_z() const {
    return bubble.get_active_z();
}

void GameWorld::set_player_minimum_light_radius(int radius) {
    bubble.set_player_minimum_light_radius(radius);
}

int GameWorld::get_player_minimum_light_radius() const {
    return bubble.get_player_minimum_light_radius();
}

void GameWorld::set_sky_light(int strength, int sight_range) {
    bubble.set_sky_light_strength(static_cast<LightStrength>(std::clamp(strength, 0, static_cast<int>(LIGHT_STRENGTH_DAYLIGHT))));
    bubble.set_sky_sight_range(std::max(sight_range, 1));
}

void GameWorld::invalidate_tile_cache(int world_x, int world_y, BubbleLayer p_layer) {
    bubble.invalidate_tile_cache(world_x, world_y, (WorldBubble::Layer)p_layer);
}

void GameWorld::invalidate_region_cache(const Rect2i& p_rect, BubbleLayer p_layer) {
    bubble.invalidate_region_cache(p_rect, (WorldBubble::Layer)p_layer);
}

Dictionary GameWorld::get_tile_metadata(const Vector2i& pos) const {
    return bubble.get_tile_metadata(pos);
}

void GameWorld::set_tile_metadata(const Vector2i& pos, const Dictionary& data) {
    bubble.set_tile_metadata(pos, data);
}

void GameWorld::clear_tile_metadata(const Vector2i& pos) {
    bubble.clear_tile_metadata(pos);
}

Dictionary GameWorld::get_region_chunk_ids(const Vector2i& regionPos) {
    return generator->get_region_chunk_ids(regionPos);
}

Vector2i GameWorld::get_start_chunk() {
    return generator->get_start_chunk();
}

PackedInt32Array GameWorld::get_region_chunks(const Vector2i& regionPos) {
    return generator->get_region_chunks(regionPos);
}

Array GameWorld::get_built_regions() const {
    return generator->get_built_regions();
}

Dictionary GameWorld::get_world_map() {
    return generator->get_world_map();
}

void GameWorld::drop_item(const Vector2i& pos, const String& item_id, int amount) {
    IdRegistry* reg = IdRegistry::get_singleton();
    if (!reg) return;
    bubble.drop_item(pos, reg->get_id(item_id), amount);
}

int GameWorld::remove_ground_item(const Vector2i& pos, const String& item_id, int amount) {
    IdRegistry* reg = IdRegistry::get_singleton();
    if (!reg || amount <= 0) return 0;
    return bubble.remove_item(pos, reg->get_id(item_id), amount);
}

Array GameWorld::get_items_at(const Vector2i& pos) const {
    return bubble.get_items_at(pos);
}

bool GameWorld::pickup_item_specific(const Vector2i& pos, const String& item_id, int amount, uint32_t entity_id) {
    return sim_director.submit_pickup(entity_id, pos, item_id, amount);
}

bool GameWorld::has_item(const Vector2i& pos) const {
    return bubble.has_items(pos);
}

Array GameWorld::generate_quest_offers(int giver_entity_id, int count) {
    if (!quest_tracker) return Array();
    return quest_tracker->generate_offers((uint32_t)giver_entity_id, count);
}

Dictionary GameWorld::generate_quest_offer(int giver_entity_id, const String& kind) {
    if (!quest_tracker) return Dictionary();
    return quest_tracker->generate_offer((uint32_t)giver_entity_id, kind);
}

Dictionary GameWorld::generate_story_quest_offer(int giver_entity_id, const String& kind) {
    if (!quest_tracker) return Dictionary();
    return quest_tracker->generate_story_offer((uint32_t)giver_entity_id, kind);
}

bool GameWorld::accept_quest(const String& quest_id) {
    if (!quest_tracker) return false;
    const Dictionary quest = quest_tracker->get_quest(quest_id);
    if (!quest_tracker->accept(quest_id)) return false;
    const int64_t giver_id = quest.get("giver_entity_id", 0);
    if (giver_id > 0) {
        promote_ambient_entity(static_cast<uint32_t>(giver_id));
    }
    return true;
}

bool GameWorld::decline_quest(const String& quest_id) {
    return quest_tracker ? quest_tracker->decline(quest_id) : false;
}

bool GameWorld::can_complete_quest(const String& quest_id) const {
    return quest_tracker ? quest_tracker->can_complete(quest_id) : false;
}

bool GameWorld::complete_quest(const String& quest_id) {
    return quest_tracker ? quest_tracker->complete(quest_id) : false;
}

Array GameWorld::get_quest_offers_for_giver(int giver_entity_id) const {
    return quest_tracker ? quest_tracker->get_offers_for((uint32_t)giver_entity_id) : Array();
}

Array GameWorld::get_active_quests() const {
    return quest_tracker ? quest_tracker->get_active() : Array();
}

Array GameWorld::get_completed_quests() const {
    return quest_tracker ? quest_tracker->get_completed() : Array();
}

Array GameWorld::get_offered_quests() const {
    return quest_tracker ? quest_tracker->get_offered() : Array();
}

Dictionary GameWorld::get_quest(const String& quest_id) const {
    return quest_tracker ? quest_tracker->get_quest(quest_id) : Dictionary();
}

bool GameWorld::is_quest_active(const String& quest_id) const {
    if (!quest_tracker) return false;
    Dictionary q = quest_tracker->get_quest(quest_id);
    return String(q.get("status", "")) == "active";
}

bool GameWorld::is_quest_completed(const String& quest_id) const {
    if (!quest_tracker) return false;
    Dictionary q = quest_tracker->get_quest(quest_id);
    return String(q.get("status", "")) == "completed";
}

bool GameWorld::is_quest_failed(const String& quest_ref, int giver_entity_id) const {
    return quest_tracker && quest_tracker->has_failed(static_cast<uint32_t>(giver_entity_id), quest_ref);
}

bool GameWorld::can_offer_quest(int giver_entity_id, const String& kind) const {
    return quest_tracker && quest_tracker->can_offer(static_cast<uint32_t>(giver_entity_id), kind);
}

bool GameWorld::is_cell_seen(const Vector2i& pos) const {
    return bubble.is_cell_seen(pos.x, pos.y);
}

Dictionary GameWorld::inspect_cell(const Vector2i& pos) const {
    Dictionary result;
    result["position"] = pos;
    result["z"] = bubble.get_active_z();

    const bool visible = bubble.is_cell_visible(pos.x, pos.y);
    const bool seen = visible || bubble.is_cell_seen(pos.x, pos.y);
    result["visibility"] = visible ? "visible" : (seen ? "remembered" : "unseen");
    if (!seen) return result;

    TileDb* tile_db = TileDb::get_singleton();
    const String tile_id = get_tile_at(pos.x, pos.y, LAYER_TILE);
    const TileInfo* tile = tile_db ? tile_db->get_tile_info(tile_id) : nullptr;
    Dictionary terrain;
    terrain["id"] = tile_id;
    terrain["name"] = tile && !tile->name.is_empty() ? tile->name : tile_id;
    terrain["solid"] = tile ? tile->solid : false;

    Array properties;
    properties.push_back(String(tile && tile->solid ? "Blocked" : "Walkable"));
    TagRegistry* tags = TagRegistry::get_singleton();
    auto add_property = [&](const char* tag, const char* label) {
        if (!tile || !tags) return;
        const uint16_t tag_id = tags->get_tag_id(tag);
        if (TagRegistry::has_tag(tag_id, tile->tags)) properties.push_back(String(label));
    };
    add_property("SMASHABLE", "Smashable");
    add_property("CAN_OPEN", "Openable");
    add_property("CAN_CLOSE", "Closable");
    add_property("ASCEND_LEVEL", "Stairs up");
    add_property("DESCENT_LEVEL", "Stairs down");
    add_property("CONTAINER", "Container");
    terrain["properties"] = properties;
    result["terrain"] = terrain;

    if (!visible) return result;

    const LightLevel light_level = bubble.get_light_level_at(pos.x, pos.y);
    switch (light_level) {
        case LightLevel::Bright: result["light"] = "Bright"; break;
        case LightLevel::Lit: result["light"] = "Lit"; break;
        case LightLevel::Low: result["light"] = "Dim"; break;
        case LightLevel::Blank:
        default: result["light"] = "Dark"; break;
    }

    if (light_reveals_detail(light_level)) {
        result["metadata"] = bubble.get_tile_metadata(pos);
    }
    const Vector2i player_pos = get_player_position();
    if (!bubble.reveals_dynamics_at(player_pos, pos.x, pos.y, light_level)) return result;

    ItemDb* item_db = ItemDb::get_singleton();
    Array items = bubble.get_items_at(pos);
    Array item_views;
    const bool adjacent_to_player = MAX(Math::abs(pos.x - player_pos.x), Math::abs(pos.y - player_pos.y)) <= 1;
    if (!tile || !tile->hides_items || adjacent_to_player) {
        for (int i = 0; i < items.size(); i++) {
            Dictionary item = items[i];
            const String item_id = item.get("id", "");
            String item_name = item_db ? item_db->get_item_name(item_id) : item_id;
            Dictionary view;
            view["id"] = item_id;
            view["name"] = item_name.is_empty() ? item_id : item_name;
            view["amount"] = item.get("amount", 1);
            item_views.push_back(view);
        }
    }
    result["items"] = item_views;

    const uint32_t entity_id = entity_tracker.get_at(Vector3i(pos.x, pos.y, bubble.get_active_z()));
    if (entity_id != INVALID_ENTITY_ID) {
        Dictionary entity_view;
        entity_view["id"] = static_cast<int64_t>(entity_id);

        String entity_name = entity_id == player_entity_id ? String("You") : get_entity_name(entity_id);
        const AnatomyData* anatomy = entity_ledger.try_get_anatomy(entity_id);
        if (entity_name.is_empty() && anatomy) {
            RaceDb* race_db = RaceDb::get_singleton();
            const RaceInfo* race = race_db ? race_db->get_race_info(anatomy->race_id) : nullptr;
            entity_name = race && !race->name.is_empty() ? race->name : anatomy->race_id.capitalize();
        }
        entity_view["name"] = entity_name.is_empty() ? String("Creature") : entity_name;
        entity_view["relation"] = entity_id == player_entity_id
            ? String("you")
            : get_entity_relation(static_cast<int>(entity_id), static_cast<int>(player_entity_id));

        const HealthData* health = entity_ledger.try_get_health(entity_id);
        if (health && anatomy) {
            const PhysiologyData* physiology =
                entity_ledger.try_get_physiology(entity_id);
            if (physiology && physiology->downed) {
                entity_view["health"] = "Downed";
            } else {
                const float fraction = MIN(
                    Anatomy::get_body_integrity(*anatomy),
                    Health::get_blood_percent(*health));
                if (fraction >= 0.9f) entity_view["health"] = "Uninjured";
                else if (fraction >= 0.65f) entity_view["health"] = "Lightly wounded";
                else if (fraction >= 0.35f) entity_view["health"] = "Wounded";
                else entity_view["health"] = "Badly wounded";
            }
        }
        if (entity_id != player_entity_id) {
            const float player_speed = sim_director.get_entity_effective_movement_speed(player_entity_id);
            const float entity_speed = sim_director.get_entity_effective_movement_speed(entity_id);
            if (player_speed > 0.0f && entity_speed > 0.0f) {
                const float ratio = entity_speed / player_speed;
                if (ratio < 0.5f) entity_view["relative_speed"] = "Much slower than you";
                else if (ratio < 0.98f) entity_view["relative_speed"] = "Slower than you";
                else if (ratio <= 1.02f) entity_view["relative_speed"] = "About as fast as you";
                else if (ratio <= 2.0f) entity_view["relative_speed"] = "Faster than you";
                else entity_view["relative_speed"] = "Much faster than you";
            }
        }
        result["entity"] = entity_view;
    }

    return result;
}

bool GameWorld::has_entity_at_cell(int x, int y) const {
    return entity_tracker.get_at(Vector3i(x, y, bubble.get_active_z())) != INVALID_ENTITY_ID;
}

Array GameWorld::request_player_path(const Vector2i& start, const Vector2i& goal) {
    return sim_director.request_player_path(start, goal);
}

Array GameWorld::find_path(const Vector2i& start, const Vector2i& goal) {
    return sim_director.find_path(start, goal);
}


uint32_t GameWorld::spawn_player(int x, int y, const String& race_id) {
    const uint32_t id = EntityFactory::create_player(race_id, Vector2i(x, y), world_seed, entity_ledger, entity_tracker, bubble, turn_scheduler);
    reveal_map(Vector2i(WorldCoords::chunk_coord(x), WorldCoords::chunk_coord(y)));
    return id;
}

uint32_t GameWorld::spawn_entity(int x, int y, const String& race_id) {
    const float spawn_time = sim_director.get_player_time();
    EntityFactory::SpawnOverrides overrides;
    return EntityFactory::create_npc(race_id, Vector2i(x, y), world_seed, entity_ledger, entity_tracker, bubble, turn_scheduler, overrides, spawn_time);
}

uint32_t GameWorld::spawn_entity_with_job(int x, int y, const String& race_id, const String& job_id) {
    const float spawn_time = sim_director.get_player_time();
    EntityFactory::SpawnOverrides overrides;
    overrides.job = job_id;
    return EntityFactory::create_npc(race_id, Vector2i(x, y), world_seed, entity_ledger, entity_tracker, bubble, turn_scheduler, overrides, spawn_time);
}

void GameWorld::despawn_entity(uint32_t entity_id) {
    if (entity_id == player_entity_id) return;
    EntityLifecycle::despawn_entity(
        entity_id,
        entity_ledger,
        entity_tracker,
        bubble,
        turn_scheduler,
        static_cast<uint32_t>(world_seed),
        false,
        &poi_registry
    );
}

Vector2i GameWorld::get_entity_position(uint32_t entity_id) const {
    const Entity* e = entity_ledger.get_entity_pool().get_entity(entity_id);
    if (e) return Vector2i(e->x, e->y);
    return Vector2i();
}

int GameWorld::get_entity_z(uint32_t entity_id) const {
    const Entity* e = entity_ledger.get_entity_pool().get_entity(entity_id);
    return e ? e->z : 0;
}

Vector2i GameWorld::get_entity_chunk(uint32_t entity_id) const {
    const Entity* e = entity_ledger.get_entity_pool().get_entity(entity_id);
    if (e) {
        int cs = WorldCoords::CHUNK_SIZE;
        return Vector2i(floor((float)e->x / cs), floor((float)e->y / cs));
    }
    return Vector2i();
}

Vector2i GameWorld::get_player_position() const {
    return get_entity_position(player_entity_id);
}

int GameWorld::get_player_z() const {
    return get_entity_z(player_entity_id);
}

Vector2i GameWorld::get_player_chunk() const {
    return get_entity_chunk(player_entity_id);
}

PackedByteArray GameWorld::get_known_chunks(const Vector2i& p_region) const {
    return map_memory.region_mask(p_region);
}

bool GameWorld::is_chunk_known(const Vector2i& p_chunk) const {
    return map_memory.is_known(p_chunk);
}

PackedInt32Array GameWorld::get_known_sites() const {
    return map_memory.known_sites();
}

// The map only learns the surface; nothing is seen of it from underground.
void GameWorld::reveal_map(const Vector2i& p_chunk) {
    if (!generator || get_player_z() < 0) return;
    std::vector<Vector2i> regions;
    if (!map_memory.reveal(p_chunk, generator->get_sites(), regions)) return;
    Array changed;
    for (const Vector2i& region : regions) changed.push_back(region);
    emit_signal("map_revealed", changed);
}

bool GameWorld::teleport_player_to_cell(const Vector2i& cell_pos) {
    Entity* player = entity_ledger.get_entity_pool().get_entity(player_entity_id);
    if (!player) return false;

    const Vector3i old_pos(player->x, player->y, player->z);
    const Vector3i new_pos(cell_pos.x, cell_pos.y, player->z);
    if (old_pos == new_pos) return true;

    const uint32_t occupant = entity_tracker.get_at(new_pos);
    if (occupant != INVALID_ENTITY_ID && occupant != player_entity_id) {
        return false;
    }

    const uint64_t packed_new_pos = WorldCoords::pack_coords_3d(new_pos.x, new_pos.y, new_pos.z);
    if (entity_archive.has_frozen_entity(packed_new_pos)) {
        return false;
    }

    const int previous_active_z = bubble.get_active_z();
    bubble.set_active_z(old_pos.z);
    bubble.remove_entity(old_pos.x, old_pos.y);

    if (!entity_tracker.move(player_entity_id, old_pos, new_pos)) {
        bubble.set_entity(old_pos.x, old_pos.y, player_entity_id);
        bubble.set_active_z(previous_active_z);
        return false;
    }

    player->x = new_pos.x;
    player->y = new_pos.y;

    if (!bubble.set_entity(new_pos.x, new_pos.y, player_entity_id)) {
        player->x = old_pos.x;
        player->y = old_pos.y;
        entity_tracker.move(player_entity_id, new_pos, old_pos);
        bubble.set_entity(old_pos.x, old_pos.y, player_entity_id);
        bubble.set_active_z(previous_active_z);
        return false;
    }

    bubble.set_active_z(previous_active_z);
    on_entity_moved(player_entity_id, cell_pos, get_player_chunk());
    return true;
}

// Lands on the open tile nearest the chunk's middle, so a jump never ends in deep water or a wall.
bool GameWorld::teleport_player_to_chunk(const Vector2i& chunk_pos) {
    const int cs = WorldCoords::CHUNK_SIZE;
    const Vector2i middle(chunk_pos.x * cs + cs / 2, chunk_pos.y * cs + cs / 2);
    const Entity* player = entity_ledger.get_entity_pool().get_entity(player_entity_id);
    TileDb* tile_db = TileDb::get_singleton();
    if (!player || !tile_db) return teleport_player_to_cell(middle);
    for (int ring = 0; ring <= cs; ring++) {
        for (int dy = -ring; dy <= ring; dy++) {
            for (int dx = -ring; dx <= ring; dx++) {
                if (std::max(std::abs(dx), std::abs(dy)) != ring) continue;
                const Vector2i cell = middle + Vector2i(dx, dy);
                const TileInfo* info = tile_db->get_tile_info(generator->get_cell(cell.x, cell.y, player->z, world_seed).top());
                if (info && !info->solid) return teleport_player_to_cell(cell);
            }
        }
    }
    return teleport_player_to_cell(middle);
}

bool GameWorld::would_player_move_fall(int target_x, int target_y) {
    const Entity* player = entity_ledger.get_entity_pool().get_entity(player_entity_id);
    if (!player) return false;

    Intent intent;
    intent.type = IntentType::MOVE;
    intent.target = Vector2i(target_x, target_y);

    MovePreview preview = ActionResolver::preview_move(intent, *player, bubble, &entity_ledger, &entity_tracker);
    return preview.can_move && preview.will_fall;
}

// --- Entity inventory wrappers ---

bool GameWorld::add_entity_inventory_item(uint32_t entity_id, const String& item_id, int amount) {
    return entity_ledger.add_inventory_item(entity_id, item_id, amount);
}

bool GameWorld::remove_entity_inventory_item(uint32_t entity_id, const String& item_id, int amount) {
    return entity_ledger.remove_inventory_item(entity_id, item_id, amount);
}

int GameWorld::get_entity_inventory_item_amount(uint32_t entity_id, const String& item_id) const {
    return entity_ledger.get_inventory_item_amount(entity_id, item_id);
}

Dictionary GameWorld::get_entity_inventory(uint32_t entity_id) const {
    return entity_ledger.get_inventory(entity_id);
}

Dictionary GameWorld::get_entity_equipment(uint32_t entity_id) const {
    return entity_ledger.get_equipment(entity_id);
}

float GameWorld::get_entity_inventory_weight(uint32_t entity_id) const {
    return entity_ledger.get_inventory_weight(entity_id);
}

bool GameWorld::begin_trade(uint32_t vendor_id) {
    return trade_system.begin_trade(player_entity_id, vendor_id);
}

void GameWorld::end_trade() {
    trade_system.end_trade();
}

bool GameWorld::trade_add_player_item(const String& item_id, int amount) {
    return trade_system.add_player_item(item_id, amount);
}

bool GameWorld::trade_add_vendor_item(const String& item_id, int amount) {
    return trade_system.add_vendor_item(item_id, amount);
}

bool GameWorld::trade_remove_player_item(const String& item_id, int amount) {
    return trade_system.remove_player_item(item_id, amount);
}

bool GameWorld::trade_remove_vendor_item(const String& item_id, int amount) {
    return trade_system.remove_vendor_item(item_id, amount);
}

Dictionary GameWorld::trade_get_summary() const {
    return trade_system.get_summary();
}

bool GameWorld::trade_can_accept() const {
    return trade_system.can_accept_trade();
}

bool GameWorld::trade_accept() {
    return trade_system.accept_trade();
}

int GameWorld::trade_get_item_value(const String& item_id, int amount, bool selling_to_vendor) const {
    return trade_system.get_item_value(item_id, amount, selling_to_vendor);
}

Dictionary GameWorld::get_entity_anatomy(uint32_t entity_id) const {
    return entity_ledger.get_anatomy(entity_id);
}

Dictionary GameWorld::get_entity_condition_status(uint32_t entity_id) const {
    Dictionary result;
    const AnatomyData* anatomy = entity_ledger.try_get_anatomy(entity_id);
    if (!anatomy) return result;

    result["entity_id"] = static_cast<int64_t>(entity_id);
    result["name"] = get_entity_name(entity_id);
    result["race_id"] = anatomy->race_id;
    const EffectsData* effects =
        entity_ledger.try_get_effects(entity_id);
    const float pain_floor = Anatomy::get_wound_pain_floor(
        *anatomy,
        effects ? Effects::total_bleed(*effects) : 0.0f);
    result["pain_floor"] = pain_floor;

    const HealthData* health = entity_ledger.try_get_health(entity_id);
    if (health) {
        result["current_blood"] = health->current_blood;
        result["max_blood"] = health->max_blood;
        result["blood"] = Health::get_blood_percent(*health);
        result["alive"] = health->alive;
    }
    result["body_integrity"] = Anatomy::get_body_integrity(*anatomy);

    const StaminaData* stamina = entity_ledger.try_get_stamina(entity_id);
    const float stamina_percent = stamina ? Stamina::get_percent(*stamina) : 1.0f;
    result["stamina"] = stamina_percent;
    if (stamina) {
        result["current_stamina"] = stamina->current_stamina;
        result["max_stamina"] = stamina->max_stamina;
        result["stamina_recovery_time"] = Stamina::time_to_full(*stamina);
    }

    if (const TirednessData* tiredness = entity_ledger.try_get_tiredness(entity_id)) {
        result["tiredness"] = tiredness->points;
        result["tiredness_stage"] = Tiredness::stage_id(Tiredness::get_stage(*tiredness));
        result["tiredness_accuracy_modifier"] = Tiredness::accuracy_modifier(*tiredness);
        result["tiredness_speed_multiplier"] = Tiredness::speed_multiplier(*tiredness);
        result["tiredness_craft_time_multiplier"] = Tiredness::craft_time_multiplier(*tiredness);
    }

    const PhysiologyData* physiology =
        entity_ledger.try_get_physiology(entity_id);
    if (physiology) {
        const float effective_pain =
            MAX(physiology->pain, pain_floor);
        const float consciousness =
            Physiology::get_consciousness_percent(*physiology);
        const float blood_percent =
            health ? Health::get_blood_percent(*health) : 0.0f;
        result["current_consciousness"] =
            physiology->current_consciousness;
        result["max_consciousness"] = physiology->max_consciousness;
        result["consciousness"] = consciousness;
        result["consciousness_ceiling"] =
            Physiology::get_consciousness_ceiling(
                *physiology,
                blood_percent,
                pain_floor) /
            physiology->max_consciousness;
        result["pain"] = effective_pain;
        result["downed"] = physiology->downed;
        result["pain_accuracy_modifier"] =
            CombatMath::pain_accuracy_modifier(effective_pain);
        result["pain_speed_multiplier"] =
            CombatMath::pain_speed_multiplier(effective_pain);
        result["consciousness_accuracy_modifier"] =
            CombatMath::consciousness_accuracy_modifier(consciousness);
        result["consciousness_speed_multiplier"] =
            CombatMath::consciousness_speed_multiplier(consciousness);
    }

    Dictionary capacities;
    auto add_capacity = [&](const String& id, const String& label, float anatomical, float value) {
        Dictionary capacity;
        capacity["id"] = id;
        capacity["label"] = label;
        capacity["anatomical"] = CLAMP(anatomical, 0.0f, 1.0f);
        capacity["value"] = CLAMP(value, 0.0f, 1.0f);
        capacities[id] = capacity;
    };

    const float anatomical_moving = Anatomy::get_moving_capacity(*anatomy);
    const float stamina_factor = stamina ? Stamina::moving_capacity_factor(*stamina) : 1.0f;
    const TirednessData* tiredness = entity_ledger.try_get_tiredness(entity_id);
    const float tiredness_factor = tiredness ? Tiredness::speed_multiplier(*tiredness) : 1.0f;
    float moving_value = anatomical_moving * stamina_factor * tiredness_factor;
    if (physiology) {
        const float effective_pain =
            MAX(physiology->pain, pain_floor);
        moving_value *= CombatMath::pain_movement_multiplier(
            effective_pain);
        moving_value *= CombatMath::consciousness_movement_multiplier(
            Physiology::get_consciousness_percent(*physiology));
    }
    add_capacity("moving", "Moving", anatomical_moving, moving_value);
    add_capacity(
        "manipulation",
        "Manipulation",
        Anatomy::get_manipulation_capacity(*anatomy),
        Anatomy::get_manipulation_capacity(*anatomy));
    add_capacity(
        "perception",
        "Perception",
        Anatomy::get_perception_capacity(*anatomy),
        Anatomy::get_perception_capacity(*anatomy));
    add_capacity(
        "speech",
        "Talking",
        Anatomy::get_speech_capacity(*anatomy),
        Anatomy::get_speech_capacity(*anatomy));
    result["capacities"] = capacities;

    Array parts;
    for (int i = 0; i < static_cast<int>(anatomy->parts.size()); ++i) {
        const BodyPart& part = anatomy->parts[i];
        Dictionary part_status;
        part_status["index"] = i;
        part_status["parent_index"] = part.parent_index;
        part_status["type_id"] = part.type_id;
        part_status["display_name"] = Anatomy::get_display_name(*anatomy, i);
        part_status["integrity"] = CLAMP(part.integrity, 0.0f, 1.0f);
        part_status["max_integrity"] = Anatomy::get_part_max_integrity(*anatomy, i);

        Array wounds;
        for (const Wound& wound : part.wounds) {
            Dictionary wound_status;
            wound_status["kind"] = wound.kind;
            wound_status["severity"] = wound.severity;
            wound_status["tended"] = wound.is_tended();
            wound_status["tend_quality"] = wound.tend_quality;
            wounds.push_back(wound_status);
        }
        part_status["wounds"] = wounds;

        Array part_effects;
        if (effects) {
            for (const Effect& effect : effects->effects) {
                if (effect.scope != static_cast<int>(EffectScope::LIMB) || effect.target_part != i) continue;
                Dictionary effect_status;
                effect_status["type"] = effect.type;
                effect_status["magnitude"] = effect.magnitude;
                effect_status["mode"] = effect.mode;
                effect_status["timer"] = effect.timer;
                part_effects.push_back(effect_status);
            }
        }
        part_status["effects"] = part_effects;
        parts.push_back(part_status);
    }
    result["parts"] = parts;

    Array hud_anatomy;
    auto add_hud_part = [&](
        const String& id,
        const String& label,
        const String& type_id,
        int occurrence
    ) {
        int found = 0;
        for (int index = 0;
             index < static_cast<int>(anatomy->parts.size());
             ++index) {
            if (anatomy->parts[index].type_id != type_id) continue;
            if (found++ != occurrence) continue;
            Dictionary hud_part;
            hud_part["id"] = id;
            hud_part["label"] = label;
            hud_part["index"] = index;
            hud_part["integrity"] = CLAMP(
                anatomy->parts[index].integrity,
                0.0f,
                1.0f);
            hud_part["current_integrity"] =
                Anatomy::get_part_current_integrity(*anatomy, index);
            hud_part["max_integrity"] =
                Anatomy::get_part_max_integrity(*anatomy, index);
            hud_anatomy.push_back(hud_part);
            return;
        }
    };
    add_hud_part("head", "Head", "head", 0);
    add_hud_part("torso", "Torso", "torso", 0);
    add_hud_part("left_arm", "L Arm", "arm", 0);
    add_hud_part("right_arm", "R Arm", "arm", 1);
    add_hud_part("left_leg", "L Leg", "leg", 0);
    add_hud_part("right_leg", "R Leg", "leg", 1);
    result["hud_anatomy"] = hud_anatomy;

    Array body_effects;
    if (effects) {
        for (const Effect& effect : effects->effects) {
            if (effect.scope != static_cast<int>(EffectScope::BODY)) continue;
            Dictionary effect_status;
            effect_status["type"] = effect.type;
            effect_status["magnitude"] = effect.magnitude;
            effect_status["mode"] = effect.mode;
            effect_status["timer"] = effect.timer;
            body_effects.push_back(effect_status);
        }
    }
    result["body_effects"] = body_effects;
    return result;
}

Dictionary GameWorld::get_entity_health_status(uint32_t entity_id) const {
    return get_entity_condition_status(entity_id);
}

String GameWorld::get_entity_gender(uint32_t entity_id) const {
    const String* value = entity_ledger.try_get_gender(entity_id);
    return value ? *value : String();
}

bool GameWorld::entity_has_sapient(uint32_t entity_id) const {
    return entity_ledger.is_sapient(entity_id);
}

int GameWorld::get_entity_friendship(uint32_t entity_id) const {
    return entity_ledger.get_friendship(entity_id);
}

int GameWorld::get_entity_romance(uint32_t entity_id) const {
    return entity_ledger.get_romance(entity_id);
}

void GameWorld::set_entity_friendship(uint32_t entity_id, int value) {
    promote_ambient_entity(entity_id);
    entity_ledger.set_friendship(entity_id, value);
}

void GameWorld::set_entity_romance(uint32_t entity_id, int value) {
    promote_ambient_entity(entity_id);
    entity_ledger.set_romance(entity_id, value);
}

int GameWorld::get_entity_social_cooldown(uint32_t entity_id) const {
    return entity_ledger.get_social_cooldown(entity_id);
}

void GameWorld::set_entity_social_cooldown(uint32_t entity_id, int turn) {
    entity_ledger.set_social_cooldown(entity_id, turn);
}

Dictionary GameWorld::get_entity_social_state(uint32_t entity_id) const {
    String json = entity_ledger.get_social_state_json(entity_id);
    if (json.is_empty()) return Dictionary();
    Variant v = JSON::parse_string(json);
    if (v.get_type() != Variant::DICTIONARY) return Dictionary();
    return v;
}

void GameWorld::set_entity_social_state(uint32_t entity_id, const Dictionary& state) {
    promote_ambient_entity(entity_id);
    String json = JSON::stringify(state);
    entity_ledger.set_social_state_json(entity_id, json);
}

void GameWorld::clear_entity_social_state(uint32_t entity_id) {
    entity_ledger.clear_social_state(entity_id);
}

String GameWorld::get_entity_name(uint32_t entity_id) const {
    const String* value = entity_ledger.try_get_name(entity_id);
    return value ? *value : String();
}

Dictionary GameWorld::get_entity_clothing(uint32_t entity_id) const {
    return entity_ledger.get_clothing(entity_id);
}

String GameWorld::get_entity_anatomy_part_name(uint32_t entity_id, int part_index) const {
    return entity_ledger.get_anatomy_part_name(entity_id, part_index);
}

bool GameWorld::equip_entity_clothing(uint32_t entity_id, int part_index, const String& item_id, const String& layer) {
    return entity_ledger.equip_clothing(entity_id, part_index, item_id, layer);
}

bool GameWorld::unequip_entity_clothing(uint32_t entity_id, const String& item_id) {
    return entity_ledger.unequip_clothing(entity_id, item_id);
}

bool GameWorld::equip_entity_clothing_by_string(uint32_t entity_id, const String& item_id) {
    return entity_ledger.equip_clothing_by_string(entity_id, item_id);
}

bool GameWorld::unequip_entity_clothing_by_string(uint32_t entity_id, const String& item_id) {
    return entity_ledger.unequip_clothing_by_string(entity_id, item_id);
}

bool GameWorld::wield_entity_weapon(uint32_t entity_id, const String& slot_name, const String& item_id) {
    return entity_ledger.wield_weapon(entity_id, slot_name, item_id);
}

bool GameWorld::unwield_entity_weapon(uint32_t entity_id, const String& slot_name) {
    return entity_ledger.unwield_weapon(entity_id, slot_name);
}

bool GameWorld::wield_entity_weapon_by_string(uint32_t entity_id, const String& item_id) {
    return entity_ledger.wield_weapon_by_string(entity_id, item_id);
}

Dictionary GameWorld::get_player_crafting_status(
    const String& recipe_id,
    const Dictionary& context
) const {
    return sim_director.get_player_crafting_status(recipe_id, context);
}

bool GameWorld::start_player_crafting(
    const String& recipe_id,
    const Dictionary& context
) {
    return sim_director.start_player_crafting(recipe_id, context);
}

bool GameWorld::start_player_wait(float seconds) {
    return sim_director.start_player_wait(seconds);
}

bool GameWorld::start_player_sleep() {
    return sim_director.start_player_sleep();
}

bool GameWorld::start_player_tending(const String& item_id) {
    return sim_director.start_player_tending(item_id);
}

Dictionary GameWorld::get_player_tending_status(const String& item_id) const {
    return sim_director.get_player_tending_status(item_id);
}

float GameWorld::get_bleed_out_time(uint32_t entity_id) const {
    return sim_director.get_bleed_out_time(entity_id);
}

void GameWorld::process_player_activity_batch() {
    sim_director.process_player_activity_batch();
}

bool GameWorld::request_player_activity_cancel() {
    return sim_director.request_activity_interruption("manual_cancel");
}

bool GameWorld::request_activity_interruption(const String& interruption_id, int source_entity) {
    return sim_director.request_activity_interruption(
        interruption_id,
        source_entity < 0 ? UINT32_MAX : static_cast<uint32_t>(source_entity)
    );
}

bool GameWorld::resolve_player_activity_interruption(const String& resolution) {
    return sim_director.resolve_player_activity_interruption(resolution);
}

Dictionary GameWorld::get_player_activity() const {
    return sim_director.get_player_activity();
}

bool GameWorld::has_player_activity() const {
    return sim_director.has_player_activity();
}

bool GameWorld::is_player_step_running() const {
    return sim_director.is_player_step_running();
}

void GameWorld::advance_player_step(float seconds) {
    sim_director.advance_player_step(seconds);
}

Dictionary GameWorld::get_visible_threat() const {
    return sim_director.get_visible_threat();
}

Dictionary GameWorld::notice_new_threats() {
    return sim_director.notice_new_threats();
}

void GameWorld::restore_player_activity() {
    sim_director.restore_player_activity();
}

bool GameWorld::submit_player_drop(const String& item_id, int amount) {
    return sim_director.submit_player_drop(item_id, amount);
}

bool GameWorld::submit_player_wield(const String& item_id) {
    return sim_director.submit_player_wield(item_id);
}

bool GameWorld::submit_player_unwield(const String& slot_name) {
    return sim_director.submit_player_unwield(slot_name);
}

bool GameWorld::submit_player_wear(const String& item_id) {
    return sim_director.submit_player_wear(item_id);
}

bool GameWorld::submit_player_remove_clothing(const String& item_id) {
    return sim_director.submit_player_remove_clothing(item_id);
}

float GameWorld::submit_player_intent(int intent_type, int target_x, int target_y, const String& param) {
    return sim_director.submit_player_intent(intent_type, target_x, target_y, param);
}

float GameWorld::submit_player_targeted_attack(int target_id, const String& attack_id, int body_part_index) {
    if (target_id < 0) return 0.0f;
    return sim_director.submit_player_targeted_attack(
        static_cast<uint32_t>(target_id),
        attack_id,
        body_part_index
    );
}

String GameWorld::get_player_movement_mode() const {
    return sim_director.get_player_movement_mode();
}

bool GameWorld::set_player_movement_mode(const String& mode_id) {
    return sim_director.set_player_movement_mode(mode_id);
}

bool GameWorld::toggle_player_run() {
    return sim_director.toggle_player_run();
}

Array GameWorld::get_player_movement_mode_options() const {
    return sim_director.get_player_movement_mode_options();
}

float GameWorld::get_entity_effective_movement_speed(uint32_t entity_id) const {
    return sim_director.get_entity_effective_movement_speed(entity_id);
}

bool GameWorld::is_entity_hostile_to(int entity_id, int target_id) const {
    if (entity_id < 0 || target_id < 0) return false;
    return sim_director.entity_is_hostile_to(static_cast<uint32_t>(entity_id), static_cast<uint32_t>(target_id));
}

bool GameWorld::is_entity_hostile_to_player(int entity_id) const {
    return is_entity_hostile_to(entity_id, static_cast<int>(player_entity_id));
}

bool GameWorld::can_interact_with_entity(int entity_id) const {
    if (entity_id < 0) return false;
    return sim_director.can_interact_with_entity(static_cast<uint32_t>(entity_id));
}

bool GameWorld::set_entity_relation(int entity_id, int target_id, const String& relation) {
    if (entity_id < 0 || target_id < 0) return false;
    promote_ambient_entity(static_cast<uint32_t>(entity_id));
    promote_ambient_entity(static_cast<uint32_t>(target_id));
    return sim_director.set_entity_relation(static_cast<uint32_t>(entity_id), static_cast<uint32_t>(target_id), relation);
}

String GameWorld::get_entity_relation(int entity_id, int target_id) const {
    if (entity_id < 0 || target_id < 0) return "neutral";
    return sim_director.get_entity_relation(static_cast<uint32_t>(entity_id), static_cast<uint32_t>(target_id));
}

bool GameWorld::start_follow(int entity_id) {
    if (entity_id < 0) return false;
    promote_ambient_entity(static_cast<uint32_t>(entity_id));
    return sim_director.start_entity_follow(static_cast<uint32_t>(entity_id));
}

bool GameWorld::set_entity_behavior(int entity_id, const String& state, int target_id) {
    if (entity_id < 0) return false;
    promote_ambient_entity(static_cast<uint32_t>(entity_id));
    const uint32_t target = target_id < 0 ? EntityPool::INVALID_ID : static_cast<uint32_t>(target_id);
    return sim_director.set_entity_behavior(static_cast<uint32_t>(entity_id), state, target);
}

String GameWorld::get_entity_behavior_state(int entity_id) const {
    if (entity_id < 0) return "";
    return sim_director.get_entity_behavior_state(static_cast<uint32_t>(entity_id));
}

int GameWorld::get_entity_behavior_target(int entity_id) const {
    if (entity_id < 0) return -1;
    const uint32_t target = sim_director.get_entity_behavior_target(static_cast<uint32_t>(entity_id));
    return target == EntityPool::INVALID_ID ? -1 : static_cast<int>(target);
}

Array GameWorld::get_player_attack_options(int target_id) {
    if (target_id < 0) return Array();
    return sim_director.get_player_attack_options(static_cast<uint32_t>(target_id));
}

Array GameWorld::get_entity_targetable_body_parts(int entity_id) const {
    if (entity_id < 0) return Array();
    return sim_director.get_entity_targetable_body_parts(static_cast<uint32_t>(entity_id));
}

Array GameWorld::get_player_targetable_body_parts(
    int target_id,
    const String& attack_id
) {
    if (target_id < 0) return Array();
    return sim_director.get_player_targetable_body_parts(
        static_cast<uint32_t>(target_id),
        attack_id);
}

bool GameWorld::can_change_z(uint32_t entity_id, int delta) {
    if (delta != 1 && delta != -1) return false;

    const Entity* entity = entity_ledger.get_entity_pool().get_entity(entity_id);
    if (!entity) return false;

    const int target_z = entity->z + delta;
    uint32_t occupant = entity_tracker.get_at(Vector3i(entity->x, entity->y, target_z));
    if (occupant != INVALID_ENTITY_ID && occupant != entity_id) return false;

    if (DebugFlags::is_debug_mode_enabled() && entity_id == player_entity_id) return true;

    TileDb* tile_db = TileDb::get_singleton();
    TagRegistry* tag_reg = TagRegistry::get_singleton();
    if (!tile_db || !tag_reg) return false;

    const uint16_t tile_id = bubble.query_tile_id_at_z(entity->x, entity->y, entity->z);
    const uint16_t required_tag = tag_reg->get_tag_id(delta > 0 ? "ASCEND_LEVEL" : "DESCENT_LEVEL");
    if (required_tag == 0 || !tile_db->has_tag(tile_id, required_tag)) return false;

    const uint16_t destination_tile_id = bubble.query_tile_id_at_z(entity->x, entity->y, target_z);
    return destination_tile_id != 0 && TraversalRules::can_enter(entity_id, destination_tile_id, entity_ledger);
}

float GameWorld::submit_player_change_z(int delta) {
    return sim_director.submit_player_change_z(delta);
}

void GameWorld::process_game_turn(float current_time) {
    sim_director.process_game_turn(current_time);
}

void GameWorld::on_entity_moved(uint32_t entity_id, const Vector2i& new_pos, const Vector2i& new_chunk) {
    if (entity_id == player_entity_id) reveal_map(new_chunk);
    emit_signal("entity_moved", entity_id, new_pos, new_chunk);
}

void GameWorld::on_entity_died(uint32_t entity_id, const String& cause) {
    emit_signal("entity_died", entity_id, cause);
}

void GameWorld::on_player_turn_ready(uint32_t entity_id) {
    emit_signal("player_turn_ready", entity_id);
}

void GameWorld::on_player_action_resolved(uint32_t entity_id, float cost, float next_turn_time) {
    emit_signal("player_action_resolved", entity_id, cost, next_turn_time);
}

void GameWorld::on_player_step_started() {
    emit_signal("player_step_started");
}

void GameWorld::on_player_step_advanced(float elapsed) {
    emit_signal("player_step_advanced", elapsed);
}

void GameWorld::on_player_action_failed(const String& failure_id) {
    emit_signal("player_action_failed", failure_id);
}

void GameWorld::on_player_movement_mode_changed(const String& mode_id, const String& reason) {
    emit_signal("player_movement_mode_changed", mode_id, reason);
}

void GameWorld::on_combat_event(uint32_t attacker_id, uint32_t defender_id, float damage, const String& result, const String& verb, const String& part) {
    if (damage > 0.0f) {
        Vector2i pos = get_entity_position(defender_id);
        const Vector2i atlas = SpriteList::find("ui", "hit");
        bubble.add_overlay(pos.x, pos.y, atlas.x, atlas.y, Color(1, 1, 1, 1), 0.1f);
    }
    emit_signal("combat_event", attacker_id, defender_id, damage, result, verb, part);
    if (damage > 0.0f && defender_id == player_entity_id) pause_on_player_hit();
}

// Time runs on within one frame, so without this a hit in the middle of an action is never drawn.
void GameWorld::pause_on_player_hit() {
    if (!renderer) return;
    const uint64_t started = Time::get_singleton()->get_ticks_usec();
    const Vector2i position = get_player_position();
    renderer->update_visuals(position, refresh_visibility(position, position));
    RenderingServer::get_singleton()->force_draw();
    OS::get_singleton()->delay_msec(PLAYER_HIT_PAUSE_MSEC);
    emit_signal("player_hit_paused", Time::get_singleton()->get_ticks_usec() - started);
}

void GameWorld::on_player_died(const String& cause) {
    emit_signal("player_died", cause);
}

void GameWorld::on_player_activity_started(const Dictionary& activity) {
    emit_signal("player_activity_started", activity);
}

void GameWorld::on_player_activity_checkpoint(const Dictionary& activity) {
    emit_signal("player_activity_checkpoint", activity);
}

void GameWorld::on_player_activity_interrupted(const Dictionary& activity) {
    emit_signal("player_activity_interrupted", activity);
}

void GameWorld::on_player_activity_completed(const Dictionary& activity) {
    emit_signal("player_activity_completed", activity);
}

void GameWorld::on_player_activity_cancelled(const Dictionary& activity) {
    emit_signal("player_activity_cancelled", activity);
}

void GameWorld::on_smash_event(uint32_t entity_id, const String& tile_id, const String& result) {
    emit_signal("smash_event", entity_id, tile_id, result);
}

void GameWorld::on_effect_event(uint32_t entity_id, const String& effect_type, const String& note, const String& part) {
    emit_signal("effect_event", entity_id, effect_type, note, part);
}

void GameWorld::on_interact_event(uint32_t entity_id, uint32_t target_id) {
    emit_signal("interact_event", entity_id, target_id);
}

void GameWorld::set_calendar_turn(int64_t calendar_turn) {
    sim_director.set_calendar_turn(calendar_turn, sim_director.get_player_time());
}

void GameWorld::update_townsfolk(int64_t calendar_turn, bool is_day) {
    set_calendar_turn(calendar_turn);
    const Entity* player = entity_ledger.get_entity_pool().get_entity(player_entity_id);
    if (!player || player->z != 0) return;
    travellers.update(calendar_turn, is_day, Vector2i(player->x, player->y), sim_director.get_player_time());
}

void GameWorld::set_screen_tiles(const Rect2i& offsets) {
    travellers.set_screen(offsets);
}

Array GameWorld::get_entity_schedule_tags(uint32_t entity_id) const {
    Array result;
    const AIData* ai = entity_ledger.try_get_ai(entity_id);
    const SocialProfileData* profile = entity_ledger.try_get_social_profile(entity_id);
    const JobInfo* job = profile && JobDb::get_singleton() ? JobDb::get_singleton()->get_job_info(profile->job) : nullptr;
    if (!ai || !job || ai->schedule_window < 0 || ai->schedule_window >= static_cast<int>(job->schedule.size())) {
        return result;
    }
    for (const String& tag : job->schedule[ai->schedule_window].tags) {
        result.push_back(tag);
    }
    return result;
}

void GameWorld::place_by_schedule(uint32_t entity_id) {
    Entity* entity = entity_ledger.get_entity_pool().get_entity(entity_id);
    AIData* ai = entity_ledger.try_get_ai(entity_id);
    LocomotionData* loco = entity_ledger.try_get_locomotion(entity_id);
    const SocialProfileData* profile = entity_ledger.try_get_social_profile(entity_id);
    if (!entity || !ai || !loco || !profile || !ai->has_routine_scope
        || ai->state != ai->home_state
        || (ai->home_state != AIState::WANDER && ai->home_state != AIState::IDLE)) {
        return;
    }
    const JobInfo* job = JobDb::get_singleton() ? JobDb::get_singleton()->get_job_info(profile->job) : nullptr;
    if (!job || job->schedule.empty()) {
        poi_registry.face_across_counter(*entity);
        return;
    }
    const int window = sim_director.schedule_window(*job, *ai, entity->next_turn_time);
    if (window < 0 || window == ai->schedule_window) return;

    poi_registry.release_for_entity(entity_id);
    AIController::reset_routine(*ai, true);
    ai->schedule_window = window;
    ai->asleep = false;
    loco->movement_mode = MovementMode::WALK;
    Locomotion::clear_path(*loco);

    std::vector<Vector3i> spots = sim_director.find_schedule_spots(
        *entity, *ai, profile->context_tags, job->schedule[window]);
    spots.erase(std::remove_if(spots.begin(), spots.end(), [&](const Vector3i& spot) {
        const uint32_t occupant = entity_tracker.get_at(spot);
        return (occupant != INVALID_ENTITY_ID && occupant != entity_id)
            || entity_archive.has_frozen_entity(WorldCoords::pack_coords_3d(spot.x, spot.y, spot.z))
            || !TraversalRules::can_enter(entity_id, bubble.query_tile_id(spot.x, spot.y), entity_ledger);
    }), spots.end());
    if (AIController::is_sleep_spot(job->schedule[window].tags)) {
        AIController::keep_own_bed(*ai, spots);
    }
    Vector3i spot;
    if (!poi_registry.try_reserve_weighted(std::move(spots), entity_id, UtilityFunctions::randf(), spot)) return;

    const Vector3i old_pos(entity->x, entity->y, entity->z);
    if (spot != old_pos) {
        bubble.remove_entity(old_pos.x, old_pos.y);
        if (!entity_tracker.move(entity_id, old_pos, spot)) {
            bubble.set_entity(old_pos.x, old_pos.y, entity_id);
            poi_registry.release_for_entity(entity_id);
            return;
        }
        entity->x = spot.x;
        entity->y = spot.y;
        if (!bubble.set_entity(spot.x, spot.y, entity_id)) {
            entity->x = old_pos.x;
            entity->y = old_pos.y;
            entity_tracker.move(entity_id, spot, old_pos);
            bubble.set_entity(old_pos.x, old_pos.y, entity_id);
            poi_registry.release_for_entity(entity_id);
            return;
        }
    }

    const PointOfInterestInfo* point = poi_registry.get(spot);
    if (point) AIController::claim_bed(*ai, spot, point->tags);
    poi_registry.face_across_counter(*entity);
    ai->routine_target = spot;
    ai->routine_has_target = true;
    ai->routine_phase = RoutinePhase::DWELLING;
    ai->routine_dwell_remaining = point ? UtilityFunctions::randi_range(point->dwell_min, point->dwell_max) : 1;
    if (point && AIController::is_sleep_spot(point->tags)) {
        ai->asleep = true;
        loco->movement_mode = MovementMode::PRONE;
    }
}

bool GameWorld::promote_ambient_entity(uint32_t entity_id) {
    return travellers.promote(entity_id);
}

Color GameWorld::debug_npc_mark(uint32_t entity_id) {
    if (!DebugFlags::is_debug_mode_enabled() || entity_id == player_entity_id) return Color(0, 0, 0, 0);
    static const Color RESIDENT(0.2f, 0.85f, 0.3f, 0.6f);
    static const Color VISITOR(0.25f, 0.5f, 1.0f, 0.6f);
    static const Color PASSER(0.75f, 0.35f, 1.0f, 0.6f);
    static const Color WORKER(1.0f, 0.8f, 0.15f, 0.6f);
    static const Color GUARD(0.95f, 0.2f, 0.2f, 0.6f);
    static const Color OTHER(0.6f, 0.6f, 0.6f, 0.6f);

    const SocialProfileData* profile = entity_ledger.try_get_social_profile(entity_id);
    if (!profile) return OTHER;
    const String& job = profile->job;
    if (job == "guard" || job == "watchman") return GUARD;
    if (const Traveller* traveller = travellers.get(entity_id)) return traveller->passing ? PASSER : VISITOR;
    if (job == "resident" || job == "villager" || job == "noble") return RESIDENT;
    if (job.begins_with("merchant_") || job == "blacksmith" || job == "tavern_worker" || job == "servant" || job == "musician") return WORKER;
    return OTHER;
}

Dictionary GameWorld::get_entity_health(uint32_t entity_id) const {
    return entity_ledger.get_health(entity_id);
}

Dictionary GameWorld::get_player_health() const {
    return get_entity_health(player_entity_id);
}

Dictionary GameWorld::get_entity_stamina(uint32_t entity_id) const {
    return entity_ledger.get_stamina(entity_id);
}

Dictionary GameWorld::get_player_stamina() const {
    return get_entity_stamina(player_entity_id);
}

Dictionary GameWorld::get_entity_effects(uint32_t entity_id) const {
    return entity_ledger.get_effects(entity_id);
}

Dictionary GameWorld::get_player_effects() const {
    return get_entity_effects(player_entity_id);
}

Dictionary GameWorld::get_entity_social_profile(uint32_t entity_id) const {
    return entity_ledger.get_social_profile(entity_id);
}

bool GameWorld::is_entity_asleep(uint32_t entity_id) const {
    const AIData* ai = entity_ledger.try_get_ai(entity_id);
    return ai && ai->asleep;
}

Array GameWorld::get_entity_active_poi_tags(uint32_t entity_id) const {
    Array result;
    const Entity* entity = entity_ledger.get_entity_pool().get_entity(entity_id);
    if (!entity) return result;

    const Vector3i position(entity->x, entity->y, entity->z);
    const PointOfInterestInfo* point = nullptr;
    const AIData* ai = entity_ledger.try_get_ai(entity_id);
    if (ai
        && ai->routine_has_target
        && ai->routine_phase == RoutinePhase::DWELLING
        && ai->routine_target == position) {
        point = poi_registry.get(ai->routine_target);
    }

    if (!point) return result;
    for (const String& tag : point->tags) {
        result.push_back(tag);
    }
    return result;
}

void GameWorld::add_overlay(int x, int y, int atlas_x, int atlas_y, const Color& color, float lifetime, bool always_visible) {
    bubble.add_overlay(x, y, (uint16_t)atlas_x, (uint16_t)atlas_y, color, lifetime, always_visible);
}

void GameWorld::remove_overlay(int x, int y) {
    bubble.remove_overlay(x, y);
}

void GameWorld::clear_overlays() {
    bubble.clear_overlays();
}

void GameWorld::sync_entity_streaming(const Vector2i& player_pos) {
    CellArea active_area = bubble.get_active_area(player_pos);
    bubble.update_active_area(active_area);

    std::vector<uint32_t> active_ids;
    entity_tracker.collect_ids(active_ids);

    std::vector<uint32_t> to_remove;
    for (uint32_t id : active_ids) {
        const Entity* entity = entity_ledger.get_entity_pool().get_entity(id);
        if (!entity) continue;
        if (id == player_entity_id) continue;
        const bool outside_active_area = !active_area.contains_offset(
            entity->x - player_pos.x, entity->y - player_pos.y);
        if (outside_active_area) {
            to_remove.push_back(id);
        }
    }

    for (uint32_t id : to_remove) {
        if (entity_ledger.is_ambient(id)) {
            travellers.despawn(id);
        } else {
            EntityLifecycle::freeze_entity(
                id,
                entity_archive,
                entity_ledger,
                entity_tracker,
                bubble,
                turn_scheduler,
                &poi_registry
            );
        }
    }

    std::vector<uint64_t> thaw_keys = entity_archive.get_frozen_keys_in_area(active_area);
    const float player_time = sim_director.get_player_time();

    std::vector<uint32_t> thawed;
    for (uint64_t key : thaw_keys) {
        const uint32_t id = EntityLifecycle::thaw_entity(
            key, entity_archive, entity_ledger, entity_tracker, bubble, turn_scheduler, player_time);
        if (id != INVALID_ENTITY_ID) thawed.push_back(id);
    }

    bubble.consume_newly_seen_cells();
    std::vector<uint64_t> newly_active_cells = bubble.consume_newly_active_cells();
    if (blank) return;
    poi_registry.prune_to_area(active_area);
    poi_registry.register_for_active_cells(newly_active_cells, *generator, world_seed);
    const std::vector<uint32_t> spawned = WorldSpawner::spawn_for_active_cells(
        static_cast<uint32_t>(world_seed),
        player_time,
        newly_active_cells,
        *generator,
        bubble,
        entity_archive,
        entity_ledger,
        entity_tracker,
        turn_scheduler,
        spawn_state
    );
    poi_registry.rebuild_reservations(entity_ledger);
    for (uint32_t id : thawed) {
        place_by_schedule(id);
    }
    for (uint32_t id : spawned) {
        place_by_schedule(id);
    }
}

// --- Save / Load ---

Dictionary GameWorld::get_save_data() const {
    return WorldSaveSerializer::build_save_data(
        world_seed,
        bubble,
        entity_ledger,
        entity_archive,
        spawn_state,
        quest_tracker.get(),
        map_memory
    );
}

void GameWorld::load_save_data(const Dictionary &p_data) {
    travellers.clear();
    poi_registry.clear();
    WorldSaveSerializer::load_save_data(
        p_data,
        world_seed,
        bubble,
        entity_ledger,
        entity_archive,
        spawn_state,
        quest_tracker.get(),
        map_memory
    );
    set_world_seed(world_seed);

    bubble.clear_active_area();
    const Entity* loaded_player = entity_ledger.get_entity_pool().get_entity(player_entity_id);
    bubble.set_active_z(loaded_player ? loaded_player->z : 0);
    bubble.rebuild_from_pool();
    entity_tracker.rebuild_from_pool(entity_ledger.get_entity_pool());
    for (uint32_t id : entity_ledger.get_entity_pool().get_live_ids()) {
        EntityLifecycle::reconcile_entity_handling(
            id,
            entity_ledger,
            bubble);
    }

    // Rebuild turn scheduler from loaded entities
    turn_scheduler.clear();
    for (uint32_t id : entity_ledger.get_entity_pool().get_live_ids()) {
        const Entity* entity = entity_ledger.get_entity_pool().get_entity(id);
        if (!entity) continue;
        if (entity_ledger.is_schedulable_actor(id)) {
            turn_scheduler.push(id, entity->next_turn_time);
        } else if (!entity_ledger.is_alive(id)) {
            continue;
        } else if (id == player_entity_id || entity_ledger.try_get_ai(id) != nullptr) {
            UtilityFunctions::printerr(
                String("[GameWorld] Loaded entity ")
                + String::num_int64(id)
                + String(" has incomplete actor components and was not scheduled.")
            );
        }
    }

    if (renderer) {
        renderer->set_world_seed(world_seed);
    }
}

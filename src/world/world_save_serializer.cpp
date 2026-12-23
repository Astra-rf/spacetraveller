#include "world_save_serializer.h"

#include "entity_archive.h"
#include "map_memory.h"
#include "quest_tracker.h"
#include "world_bubble.h"
#include "world_spawn_state.h"
#include "entities/entity_ledger.h"

#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/variant.hpp>

using namespace godot;

Dictionary WorldSaveSerializer::build_save_data(
    int world_seed,
    const WorldBubble& bubble,
    const EntityLedger& entity_ledger,
    const EntityArchive& entity_archive,
    const WorldSpawnState& spawn_state,
    const QuestTracker* quest_tracker,
    const MapMemory& map_memory
) {
    Dictionary data;
    data["seed"] = world_seed;

    data["dropped_items"] = bubble.serialize_ground_items();
    data["tile_metadata"] = bubble.serialize_tile_metadata();
    data["tile_id_cache"] = bubble.get_tile_id_cache(WorldBubble::LAYER_TILE);
    data["seen_cells"] = bubble.get_seen_cells();
    data["entity_ledger"] = entity_ledger.serialize();
    data["frozen_entities"] = entity_archive.serialize();
    data["world_spawn_state"] = spawn_state.serialize();
    data["map_memory"] = map_memory.serialize();

    if (quest_tracker) {
        data["quest_tracker"] = quest_tracker->serialize();
    }

    return data;
}

void WorldSaveSerializer::load_save_data(
    const Dictionary& data,
    int& world_seed,
    WorldBubble& bubble,
    EntityLedger& entity_ledger,
    EntityArchive& entity_archive,
    WorldSpawnState& spawn_state,
    QuestTracker* quest_tracker,
    MapMemory& map_memory
) {
    world_seed = data.get("seed", 0);

    bubble.deserialize_ground_items(data.get("dropped_items", Dictionary()));
    bubble.deserialize_tile_metadata(data.get("tile_metadata", Dictionary()));
    bubble.set_tile_id_cache(data.get("tile_id_cache", Dictionary()), WorldBubble::LAYER_TILE);
    bubble.set_seen_cells(data.get("seen_cells", Array()));
    entity_ledger.deserialize(data.get("entity_ledger", Dictionary()));
    entity_archive.deserialize(data.get("frozen_entities", Dictionary()));

    Dictionary spawn_state_data = data.get("world_spawn_state", Dictionary());
    if (spawn_state_data.is_empty()) {
        spawn_state_data = data.get("entity_spawn_tracker", Dictionary());
    }
    spawn_state.deserialize(spawn_state_data);
    map_memory.deserialize(data["map_memory"]);

    if (quest_tracker) {
        quest_tracker->deserialize(data.get("quest_tracker", Dictionary()));
    }
}

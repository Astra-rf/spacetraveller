#include "traversal_snapshot.h"
#include "world_bubble.h"
#include "entities/entity_ledger.h"
#include "world/traversal_rules.h"
#include "core/world_coords.h"
#include "core/tag_registry.h"
#include "data/tile_db.h"

using namespace godot;

TraversalSnapshot::TraversalSnapshot(
    WorldBubble* p_bubble,
    const Vector2i& p_start,
    const EntityLedger* p_ledger,
    uint32_t p_entity_id,
    const String& p_traversal_profile,
    bool p_allow_openable_tiles
) : bubble(p_bubble),
    ledger(p_ledger),
    entity_id(p_entity_id),
    traversal_profile(p_traversal_profile),
    allow_openable_tiles(p_allow_openable_tiles),
    start(p_start) {}

bool TraversalSnapshot::compute_walkable(int x, int y) const {
    if (!bubble) return false;

    const uint16_t tile_id = bubble->query_tile_id(x, y);
    if (ledger && entity_id != INVALID_ENTITY_ID) {
        return allow_openable_tiles
            ? TraversalRules::can_enter_or_open(entity_id, tile_id, *ledger)
            : TraversalRules::can_enter(entity_id, tile_id, *ledger);
    }
    if (!traversal_profile.is_empty()) {
        return allow_openable_tiles
            ? TraversalRules::can_profile_enter_or_open(traversal_profile, tile_id)
            : TraversalRules::can_profile_enter(traversal_profile, tile_id);
    }
    return allow_openable_tiles
        ? TraversalRules::can_profile_enter_or_open("walker", tile_id)
        : TraversalRules::can_profile_enter("walker", tile_id);
}

void TraversalSnapshot::set_prefer_roads(bool p_prefer_roads) {
    TagRegistry* tags = TagRegistry::get_singleton();
    road_tag = p_prefer_roads && tags ? tags->get_tag_id("ROAD") : 0;
    cost_cache.clear();
}

uint8_t TraversalSnapshot::compute_cost(int x, int y) const {
    if (!compute_walkable(x, y)) return 0;
    if (road_tag == 0) return 1;
    TileDb* tile_db = TileDb::get_singleton();
    const bool road = tile_db && tile_db->has_tag(bubble->query_cell(x, y).ground, road_tag);
    return road ? ROAD_COST : OFF_ROAD_COST;
}

bool TraversalSnapshot::is_walkable(int x, int y) const {
    if (x == start.x && y == start.y) return true;
    return movement_cost(x, y) > 0;
}

int TraversalSnapshot::movement_cost(int x, int y) const {
    const uint64_t key = WorldCoords::pack_coords(x, y);
    auto it = cost_cache.find(key);
    if (it != cost_cache.end()) return it->second;
    const uint8_t cost = compute_cost(x, y);
    cost_cache[key] = cost;
    return cost;
}

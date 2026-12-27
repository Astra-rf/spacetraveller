#include "traveller_director.h"

#include "components/ai_controller.h"
#include "components/locomotion.h"
#include "core/tag_registry.h"
#include "data/entity_group_db.h"
#include "data/job_db.h"
#include "data/tile_db.h"
#include "entities/entity_factory.h"
#include "entities/entity_ledger.h"
#include "entities/entity_pool.h"
#include "entities/entity_tracker.h"
#include "entity_lifecycle.h"
#include "path/pathfinder.h"
#include "point_of_interest_registry.h"
#include "turn_scheduler.h"
#include "core/id_registry.h"
#include "core/world_coords.h"
#include "world_bubble.h"
#include "world_generator.h"

#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>
#include <unordered_set>

using namespace godot;

namespace {

int chebyshev_distance(const Vector3i& p_a, const Vector3i& p_b) {
    return std::max(std::abs(p_a.x - p_b.x), std::abs(p_a.y - p_b.y));
}

bool read_range(const Dictionary& p_row, const char* p_key, int& r_min, int& r_max) {
    const Array range = p_row.get(p_key, Array());
    if (range.size() != 2) return false;
    r_min = std::max(0, static_cast<int>(range[0]));
    r_max = std::max(r_min, static_cast<int>(range[1]));
    return true;
}

}

void TravellerDirector::configure(
    WorldBubble* p_bubble,
    EntityLedger* p_ledger,
    EntityTracker* p_tracker,
    TurnScheduler* p_scheduler,
    PointOfInterestRegistry* p_poi_registry,
    const Pathfinder* p_pathfinder,
    WorldGenerator* p_generator,
    const int* p_world_seed
) {
    bubble = p_bubble;
    ledger = p_ledger;
    tracker = p_tracker;
    scheduler = p_scheduler;
    poi_registry = p_poi_registry;
    pathfinder = p_pathfinder;
    generator = p_generator;
    world_seed = p_world_seed;
    load_config();
    load_venues();
}

void TravellerDirector::load_config() {
    const String path = "res://data/populations/travellers.json";
    const Variant parsed = JSON::parse_string(FileAccess::get_file_as_string(path));
    if (parsed.get_type() != Variant::DICTIONARY) {
        UtilityFunctions::push_error("[TravellerDirector] Invalid config: ", path);
        enabled = false;
        return;
    }
    const Dictionary root = parsed;
    enabled = static_cast<bool>(root.get("enabled", true));
    groups.clear();
    const Array rows = root.get("groups", Array());
    for (int i = 0; i < rows.size(); i++) {
        if (rows[i].get_type() != Variant::DICTIONARY) continue;
        const Dictionary row = rows[i];
        Group group;
        group.entity_group = String(row.get("entity_group", ""));
        group.day_target = std::max(0, static_cast<int>(row.get("day_target", 0)));
        group.night_target = std::max(0, static_cast<int>(row.get("night_target", 0)));
        read_range(row, "spawn_turns", group.spawn_min, group.spawn_max);
        if (!group.entity_group.is_empty()) groups.push_back(group);
    }
}

void TravellerDirector::load_venues() {
    const String path = "res://data/populations/venues.json";
    const Variant parsed = JSON::parse_string(FileAccess::get_file_as_string(path));
    venues.clear();
    if (parsed.get_type() != Variant::DICTIONARY) {
        UtilityFunctions::push_error("[TravellerDirector] Invalid config: ", path);
        return;
    }
    const Dictionary root = parsed;
    visitor_group = String(root.get("entity_group", ""));
    read_range(root, "spawn_turns", visitor_spawn_min, visitor_spawn_max);
    const Array rows = root.get("venues", Array());
    for (int i = 0; i < rows.size(); i++) {
        if (rows[i].get_type() != Variant::DICTIONARY) continue;
        const Dictionary row = rows[i];
        Venue venue;
        venue.chunk = String(row.get("chunk", ""));
        venue.structure = String(row.get("structure", ""));
        if (venue.chunk.is_empty() == venue.structure.is_empty()) continue;
        read_range(row, "visits", venue.visits_min, venue.visits_max);
        venue.visits_min = std::max(1, venue.visits_min);
        venue.visits_max = std::max(venue.visits_min, venue.visits_max);
        const Array crowds = row.get("crowds", Array());
        for (int j = 0; j < crowds.size(); j++) {
            if (crowds[j].get_type() != Variant::DICTIONARY) continue;
            const Dictionary crowd_row = crowds[j];
            const Array hours = crowd_row.get("hours", Array());
            if (hours.size() != 2) continue;
            Crowd crowd;
            crowd.start_second = static_cast<int>(std::round(double(hours[0]) * 3600.0)) % 86400;
            crowd.end_second = static_cast<int>(std::round(double(hours[1]) * 3600.0)) % 86400;
            crowd.count = std::max(0, static_cast<int>(crowd_row.get("count", 0)));
            venue.crowds.push_back(crowd);
        }
        venues.push_back(venue);
    }
}

int TravellerDirector::Venue::crowd_at(int p_second_of_day) const {
    for (const Crowd& crowd : crowds) {
        const bool open = crowd.start_second == crowd.end_second
            || (crowd.start_second < crowd.end_second
                ? p_second_of_day >= crowd.start_second && p_second_of_day < crowd.end_second
                : p_second_of_day >= crowd.start_second || p_second_of_day < crowd.end_second);
        if (open) return crowd.count;
    }
    return 0;
}

void TravellerDirector::clear() {
    travellers.clear();
    for (Group& group : groups) group.next_spawn_turn = std::numeric_limits<int64_t>::min();
    venue_of_chunk.clear();
    loaded_venues.clear();
    spawn_serial = 0;
}

int TravellerDirector::group_count(int p_group) const {
    int count = 0;
    for (const auto& pair : travellers) {
        if (pair.second.group == p_group) ++count;
    }
    return count;
}

std::vector<Vector3i> TravellerDirector::edge_roads(const Vector2i& p_center) const {
    std::vector<Vector3i> roads;
    TileDb* tile_db = TileDb::get_singleton();
    TagRegistry* tags = TagRegistry::get_singleton();
    if (!bubble || !tracker || !generator || !tile_db || !tags) return roads;
    const uint16_t road_tag = tags->get_tag_id("ROAD");
    if (road_tag == 0) return roads;

    const int z = bubble->get_active_z();
    const int radius = bubble->get_active_radius() - 2;
    auto consider = [&](int x, int y) {
        const TileCell cell = bubble->query_cell_at_z(x, y, z);
        const TileInfo* tile = tile_db->get_tile_info(cell.top());
        if (!tile || tile->solid || !tile_db->has_tag(cell.ground, road_tag)) return;
        if (!generator->is_city_street(x, y)) return;
        if (!hidden(Vector3i(x, y, z))) return;
        if (tracker->get_at(Vector3i(x, y, z)) != EntityPool::INVALID_ID) return;
        roads.push_back(Vector3i(x, y, z));
    };
    for (int offset = -radius; offset < radius; ++offset) {
        consider(p_center.x + offset, p_center.y - radius);
        consider(p_center.x + radius, p_center.y + offset);
        consider(p_center.x - offset, p_center.y + radius);
        consider(p_center.x - radius, p_center.y - offset);
    }
    return roads;
}

Rect2i TravellerDirector::view_area() const {
    const Entity* player = ledger->get_entity_pool().get_entity(EntityPool::PLAYER_ID);
    if (!player || !screen.has_area()) return Rect2i();
    return Rect2i(screen.position + Vector2i(player->x, player->y), screen.size);
}

bool TravellerDirector::hidden(const Vector3i& p_position) const {
    if (!bubble->is_cell_visible(p_position.x, p_position.y)) return true;
    const Rect2i view = view_area();
    return view.has_area() && !view.has_point(Vector2i(p_position.x, p_position.y));
}

bool TravellerDirector::pick_crossing(
    const std::vector<Vector3i>& p_roads,
    Rng::Seeded& r_rng,
    Vector3i& r_entry,
    Vector3i& r_exit
) const {
    constexpr int ROUTE_TRIES = 8;
    constexpr int FALLBACK_VIEW_RADIUS = 8;
    if (!pathfinder) return false;
    const int ring = bubble->get_active_radius() - 2;
    Rect2i view = view_area();
    if (!view.has_area()) {
        const Entity* player = ledger->get_entity_pool().get_entity(EntityPool::PLAYER_ID);
        if (!player) return false;
        view = Rect2i(
            player->x - FALLBACK_VIEW_RADIUS, player->y - FALLBACK_VIEW_RADIUS,
            FALLBACK_VIEW_RADIUS * 2 + 1, FALLBACK_VIEW_RADIUS * 2 + 1);
    }

    std::vector<std::vector<Vector3i>> exits(p_roads.size());
    std::vector<int> entries;
    for (int i = 0; i < static_cast<int>(p_roads.size()); ++i) {
        for (const Vector3i& road : p_roads) {
            if (chebyshev_distance(p_roads[i], road) >= ring) exits[i].push_back(road);
        }
        if (!exits[i].empty()) entries.push_back(i);
    }
    if (entries.empty()) return false;

    for (int attempt = 0; attempt < ROUTE_TRIES; ++attempt) {
        const int index = entries[r_rng.range(0, static_cast<int>(entries.size()) - 1)];
        const Vector3i& entry = p_roads[index];
        const Vector3i& exit = exits[index][r_rng.range(0, static_cast<int>(exits[index].size()) - 1)];
        TraversalSnapshot traversal = bubble->build_traversal_snapshot(Vector2i(entry.x, entry.y));
        traversal.set_prefer_roads(true);
        PathRequest request;
        request.start = Vector2i(entry.x, entry.y);
        request.goal = Vector2i(exit.x, exit.y);
        request.flags = PATH_FLAG_ALLOW_DIAGONAL;
        const PathResult route = pathfinder->find_path(request, traversal);
        if (!route.found) continue;
        for (const Vector2i& step : route.waypoints) {
            if (!view.has_point(step)) continue;
            r_entry = entry;
            r_exit = exit;
            return true;
        }
    }
    return false;
}

Rng::Seeded TravellerDirector::next_rng(const Vector2i& p_position, int64_t p_calendar_turn, uint64_t& r_salt) {
    r_salt = Rng::mix64(static_cast<uint64_t>(p_calendar_turn) ^ (++spawn_serial << 24));
    return Rng::at(static_cast<uint32_t>(*world_seed), p_position, Rng::SPAWN, r_salt);
}

uint32_t TravellerDirector::create(
    const EntityGroupEntry& p_entry,
    const Vector3i& p_position,
    uint64_t p_salt,
    Rng::Seeded& r_rng
) {
    const Entity* player = ledger->get_entity_pool().get_entity(EntityPool::PLAYER_ID);
    if (!player) return EntityPool::INVALID_ID;
    EntityFactory::SpawnOverrides overrides;
    overrides.job = p_entry.job;
    overrides.person_class = p_entry.person_class;
    overrides.dialogue_id = p_entry.dialogue_id;
    overrides.faction = p_entry.faction;
    overrides.reaction_policy = p_entry.reaction_policy;
    overrides.downed_target_policy = p_entry.downed_target_policy;
    overrides.reaction_radius = p_entry.reaction_radius;
    overrides.ai_state = p_entry.ai_state;
    overrides.identity_salt = p_salt;
    const uint32_t id = EntityFactory::create_npc(
        p_entry.entity, Vector2i(p_position.x, p_position.y), *world_seed, *ledger, *tracker, *bubble, *scheduler,
        overrides, player->next_turn_time + 0.1f + r_rng.unit() * 0.8f);
    if (id != EntityPool::INVALID_ID) ledger->mark_ambient(id);
    return id;
}

void TravellerDirector::spawn_passer(int p_group, const Vector2i& p_center, int64_t p_calendar_turn) {
    EntityGroupDb* entity_groups = EntityGroupDb::get_singleton();
    if (!entity_groups || !world_seed) return;
    const std::vector<Vector3i> roads = edge_roads(p_center);
    if (roads.empty()) return;
    uint64_t salt = 0;
    Rng::Seeded rng = next_rng(p_center, p_calendar_turn, salt);
    const EntityGroupEntry* entry = entity_groups->pick_weighted_entry(groups[p_group].entity_group, rng);
    if (!entry || entry->none || entry->entity.is_empty()) return;

    Traveller traveller;
    traveller.group = p_group;
    traveller.passing = true;
    traveller.leaving = true;
    traveller.has_exit = true;
    Vector3i start;
    if (!pick_crossing(roads, rng, start, traveller.exit)) return;
    const uint32_t id = create(*entry, start, salt, rng);
    if (id != EntityPool::INVALID_ID) travellers[id] = traveller;
}

int TravellerDirector::venue_at(int p_chunk_x, int p_chunk_y) {
    const uint64_t key = WorldCoords::pack_coords(p_chunk_x, p_chunk_y);
    auto cached = venue_of_chunk.find(key);
    if (cached != venue_of_chunk.end()) return cached->second;
    IdRegistry* ids = IdRegistry::get_singleton();
    const uint16_t chunk_id = generator->get_biome_id_for_chunk(p_chunk_x, p_chunk_y, 0, *world_seed);
    int found = -1;
    for (int i = 0; ids && i < static_cast<int>(venues.size()); i++) {
        if (!venues[i].chunk.is_empty() && ids->get_id(venues[i].chunk) == chunk_id) found = i;
    }
    venue_of_chunk[key] = found;
    return found;
}

void TravellerDirector::update_venues(int64_t p_calendar_turn, const Vector2i& p_center) {
    if (!generator || !world_seed || !poi_registry || venues.empty() || visitor_group.is_empty()) return;
    const int reach = bubble->get_active_radius();
    const int half = WorldCoords::CHUNK_SIZE / 2;
    const Vector3i center(p_center.x, p_center.y, 0);
    std::unordered_set<uint64_t> in_reach;
    auto tend = [&](int p_venue, uint64_t p_key, const Vector3i& p_anchor) {
        if (chebyshev_distance(p_anchor, center) > reach) return;
        in_reach.insert(p_key);
        auto loaded = loaded_venues.try_emplace(p_key, LoadedVenue{p_venue, p_calendar_turn, p_calendar_turn}).first;
        tend_venue(p_key, loaded->second, p_anchor, p_calendar_turn);
    };
    for (int cy = WorldCoords::chunk_coord(p_center.y - reach); cy <= WorldCoords::chunk_coord(p_center.y + reach); ++cy) {
        for (int cx = WorldCoords::chunk_coord(p_center.x - reach); cx <= WorldCoords::chunk_coord(p_center.x + reach); ++cx) {
            const int venue = venue_at(cx, cy);
            if (venue < 0) continue;
            const Vector3i middle(cx * WorldCoords::CHUNK_SIZE + half, cy * WorldCoords::CHUNK_SIZE + half, 0);
            tend(venue, WorldCoords::pack_coords_3d(middle.x, middle.y, middle.z), middle);
        }
    }
    for (int i = 0; i < static_cast<int>(venues.size()); i++) {
        if (venues[i].structure.is_empty()) continue;
        for (const auto& [origin, spot] : poi_registry->find_structure_spots(venues[i].structure)) {
            if (generator->is_city_street(spot.x, spot.y)) tend(i, origin, spot);
        }
    }
    for (auto it = loaded_venues.begin(); it != loaded_venues.end();) {
        if (in_reach.count(it->first)) ++it;
        else it = loaded_venues.erase(it);
    }
}

void TravellerDirector::tend_venue(
    uint64_t p_key,
    LoadedVenue& r_loaded,
    const Vector3i& p_middle,
    int64_t p_calendar_turn
) {
    const Venue& venue = venues[r_loaded.venue];
    const int second = static_cast<int>(((p_calendar_turn % 86400) + 86400) % 86400);
    const int wanted = venue.crowd_at(second);
    int present = 0;
    for (auto& pair : travellers) {
        Traveller& traveller = pair.second;
        if (traveller.group >= 0 || traveller.venue != p_key) continue;
        if (wanted == 0) traveller.leaving = true;
        if (!traveller.leaving) ++present;
    }
    // A venue just loaded, or not looked at for a while (a wait), gets its crowd seated directly.
    const bool catch_up = !r_loaded.seated
        || p_calendar_turn - r_loaded.last_tended_turn > visitor_spawn_max;
    r_loaded.last_tended_turn = p_calendar_turn;
    if (catch_up) {
        r_loaded.seated = seat_visitors(p_key, venue, p_middle, wanted - present, p_calendar_turn);
        return;
    }
    if (present >= wanted || p_calendar_turn < r_loaded.next_spawn_turn) return;
    walk_in_visitor(p_key, venue, p_middle, p_calendar_turn);
    r_loaded.next_spawn_turn = p_calendar_turn + UtilityFunctions::randi_range(visitor_spawn_min, visitor_spawn_max);
}

bool TravellerDirector::seat_visitors(
    uint64_t p_key,
    const Venue& p_venue,
    const Vector3i& p_middle,
    int p_count,
    int64_t p_calendar_turn
) {
    EntityGroupDb* entity_groups = EntityGroupDb::get_singleton();
    JobDb* jobs = JobDb::get_singleton();
    if (p_count <= 0) return true;
    if (!entity_groups || !jobs || !poi_registry) return false;
    uint64_t salt = 0;
    Rng::Seeded rng = next_rng(Vector2i(p_middle.x, p_middle.y), p_calendar_turn, salt);
    const Vector2i home(p_middle.x, p_middle.y);

    for (int i = 0; i < p_count; i++) {
        const EntityGroupEntry* entry = entity_groups->pick_weighted_entry(visitor_group, rng);
        const JobInfo* job = entry && !entry->none ? jobs->get_job_info(entry->job) : nullptr;
        if (!job) return false;
        const int window = job->schedule_window_at(p_calendar_turn, home);
        if (window < 0) return false;
        Array roles;
        for (const String& role : job->context_tags) roles.push_back(role);
        std::vector<Vector3i> spots = poi_registry->find_compatible_near(
            p_middle, job->schedule[window].radius, roles, job->schedule[window].tags);
        if (spots.empty()) return i > 0;
        spots.erase(std::remove_if(spots.begin(), spots.end(), [&](const Vector3i& spot) {
            return tracker->get_at(spot) != EntityPool::INVALID_ID;
        }), spots.end());
        if (spots.empty()) return true;
        const Vector3i spot = spots[rng.range(0, static_cast<int>(spots.size()) - 1)];

        const uint32_t id = create(*entry, spot, salt + i, rng);
        if (id == EntityPool::INVALID_ID) continue;
        AIData* ai = ledger->try_get_ai(id);
        const PointOfInterestInfo* point = poi_registry->get(spot);
        if (ai && point && poi_registry->try_reserve(spot, id)) {
            ai->home_position = home;
            ai->schedule_window = window;
            ai->routine_target = spot;
            ai->routine_has_target = true;
            ai->routine_phase = RoutinePhase::DWELLING;
            ai->routine_dwell_remaining = rng.range(point->dwell_min, point->dwell_max);
            poi_registry->face_across_counter(*ledger->get_entity_pool().get_entity(id));
        }
        Traveller visitor;
        visitor.venue = p_key;
        visitor.visits_left = rng.range(p_venue.visits_min, p_venue.visits_max);
        travellers[id] = visitor;
    }
    return true;
}

void TravellerDirector::walk_in_visitor(
    uint64_t p_key,
    const Venue& p_venue,
    const Vector3i& p_middle,
    int64_t p_calendar_turn
) {
    EntityGroupDb* entity_groups = EntityGroupDb::get_singleton();
    const Entity* player = ledger->get_entity_pool().get_entity(EntityPool::PLAYER_ID);
    if (!entity_groups || !player) return;
    const std::vector<Vector3i> roads = edge_roads(Vector2i(player->x, player->y));
    if (roads.empty()) return;
    uint64_t salt = 0;
    Rng::Seeded rng = next_rng(Vector2i(p_middle.x, p_middle.y), p_calendar_turn, salt);
    const EntityGroupEntry* entry = entity_groups->pick_weighted_entry(visitor_group, rng);
    if (!entry || entry->none || entry->entity.is_empty()) return;
    const Vector3i start = roads[rng.range(0, static_cast<int>(roads.size()) - 1)];
    const uint32_t id = create(*entry, start, salt, rng);
    if (id == EntityPool::INVALID_ID) return;
    if (AIData* ai = ledger->try_get_ai(id)) ai->home_position = Vector2i(p_middle.x, p_middle.y);
    Traveller visitor;
    visitor.venue = p_key;
    visitor.visits_left = rng.range(p_venue.visits_min, p_venue.visits_max);
    travellers[id] = visitor;
}

void TravellerDirector::update(int64_t p_calendar_turn, bool p_is_day, const Vector2i& p_player_position) {
    if (!enabled || !ledger || !bubble) return;
    for (auto it = travellers.begin(); it != travellers.end();) {
        if (ledger->is_alive(it->first) && ledger->is_ambient(it->first)) ++it;
        else it = travellers.erase(it);
    }
    for (int i = 0; i < static_cast<int>(groups.size()); i++) {
        Group& group = groups[i];
        if (group.next_spawn_turn == std::numeric_limits<int64_t>::min()
            || group.next_spawn_turn - p_calendar_turn > group.spawn_max) {
            group.next_spawn_turn = p_calendar_turn;
        }
        if (p_calendar_turn < group.next_spawn_turn) continue;
        if (group_count(i) < (p_is_day ? group.day_target : group.night_target)) {
            spawn_passer(i, p_player_position, p_calendar_turn);
        }
        group.next_spawn_turn = p_calendar_turn + UtilityFunctions::randi_range(group.spawn_min, group.spawn_max);
    }
    update_venues(p_calendar_turn, p_player_position);
}

Traveller* TravellerDirector::get(uint32_t p_entity_id) {
    auto it = travellers.find(p_entity_id);
    return it == travellers.end() ? nullptr : &it->second;
}

void TravellerDirector::finish_visit(uint32_t p_entity_id) {
    Traveller* traveller = get(p_entity_id);
    if (traveller && --traveller->visits_left <= 0) traveller->leaving = true;
}

bool TravellerDirector::find_exit(
    uint32_t p_entity_id,
    const Vector3i& p_from,
    const Vector2i& p_player_position
) {
    Traveller* traveller = get(p_entity_id);
    if (!traveller) return false;
    const std::vector<Vector3i> roads = edge_roads(p_player_position);
    if (roads.empty()) return false;
    traveller->exit = *std::min_element(roads.begin(), roads.end(), [&](const Vector3i& a, const Vector3i& b) {
        return chebyshev_distance(a, p_from) < chebyshev_distance(b, p_from);
    });
    traveller->has_exit = true;
    return true;
}

bool TravellerDirector::try_depart(uint32_t p_entity_id, const Vector3i& p_position) {
    Traveller* traveller = get(p_entity_id);
    if (!traveller || !traveller->has_exit || p_position != traveller->exit) return false;
    if (!hidden(p_position)) {
        traveller->has_exit = false;
        return false;
    }
    despawn(p_entity_id);
    return true;
}

void TravellerDirector::despawn(uint32_t p_entity_id) {
    if (!ledger || !ledger->is_ambient(p_entity_id)) return;
    release(p_entity_id);
    EntityLifecycle::despawn_entity(
        p_entity_id, *ledger, *tracker, *bubble, *scheduler,
        world_seed ? static_cast<uint32_t>(*world_seed) : 0, false, poi_registry);
}

void TravellerDirector::release(uint32_t p_entity_id) {
    if (poi_registry) poi_registry->release_for_entity(p_entity_id);
    travellers.erase(p_entity_id);
}

bool TravellerDirector::promote(uint32_t p_entity_id) {
    if (!ledger || !ledger->is_ambient(p_entity_id)) return false;
    release(p_entity_id);
    ledger->promote_to_persistent(p_entity_id);
    AIData* ai = ledger->try_get_ai(p_entity_id);
    const Entity* entity = ledger->get_entity_pool().get_entity(p_entity_id);
    if (ai) {
        AIController::reset_routine(*ai, true);
        ai->home_state = AIState::WANDER;
        if (entity) ai->home_position = Vector2i(entity->x, entity->y);
    }
    if (LocomotionData* loco = ledger->try_get_locomotion(p_entity_id)) {
        Locomotion::clear_path(*loco);
    }
    return true;
}

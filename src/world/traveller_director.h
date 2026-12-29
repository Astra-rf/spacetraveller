#ifndef SPACETRAVELLER_TRAVELLER_DIRECTOR_H
#define SPACETRAVELLER_TRAVELLER_DIRECTOR_H

#include <godot_cpp/variant/rect2i.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/vector2i.hpp>
#include <godot_cpp/variant/vector3i.hpp>

#include "core/rng.h"

#include <cstdint>
#include <limits>
#include <unordered_map>
#include <vector>

namespace godot {

class EntityLedger;
class EntityTracker;
struct EntityGroupEntry;
class Pathfinder;
class PointOfInterestRegistry;
class TurnScheduler;
class WorldBubble;
class WorldGenerator;

// group >= 0: a passer-through from that group; otherwise a visitor of the venue chunk.
struct Traveller {
    int group = -1;
    uint64_t venue = 0;
    int visits_left = 1;
    bool passing = false;
    bool leaving = false;
    bool has_exit = false;
    Vector3i exit;
};

class TravellerDirector {
    struct Group {
        String entity_group;
        int day_target = 0;
        int night_target = 0;
        int spawn_min = 30;
        int spawn_max = 240;
        int64_t next_spawn_turn = std::numeric_limits<int64_t>::min();
    };

    struct Crowd {
        int start_second = 0;
        int end_second = 0;
        int count = 0;
    };

    // A venue is a chunk type (tavern, market) or a structure placed anywhere (carriage).
    struct Venue {
        String chunk;
        String structure;
        int visits_min = 1;
        int visits_max = 1;
        std::vector<Crowd> crowds;

        int crowd_at(int p_second_of_day) const;
    };

    struct LoadedVenue {
        int venue = 0;
        int64_t next_spawn_turn = 0;
        int64_t last_tended_turn = 0;
        bool seated = false;
    };

    WorldBubble* bubble = nullptr;
    EntityLedger* ledger = nullptr;
    EntityTracker* tracker = nullptr;
    TurnScheduler* scheduler = nullptr;
    PointOfInterestRegistry* poi_registry = nullptr;
    const Pathfinder* pathfinder = nullptr;
    WorldGenerator* generator = nullptr;
    const int* world_seed = nullptr;

    bool enabled = true;
    std::vector<Group> groups;
    std::unordered_map<uint32_t, Traveller> travellers;
    uint64_t spawn_serial = 0;
    float player_time = 0.0f;
    Rect2i screen;

    String visitor_group;
    int visitor_spawn_min = 30;
    int visitor_spawn_max = 120;
    std::vector<Venue> venues;
    std::unordered_map<uint64_t, int> venue_of_chunk;
    std::unordered_map<uint64_t, LoadedVenue> loaded_venues;

    void load_config();
    void load_venues();
    std::vector<Vector3i> edge_roads(const Vector2i& p_center) const;
    Rect2i view_area() const;
    bool pick_crossing(const std::vector<Vector3i>& p_roads, Rng::Seeded& r_rng, Vector3i& r_entry, Vector3i& r_exit) const;
    int group_count(int p_group) const;
    Rng::Seeded next_rng(const Vector2i& p_position, int64_t p_calendar_turn, uint64_t& r_salt);
    uint32_t create(const EntityGroupEntry& p_entry, const Vector3i& p_position, uint64_t p_salt, Rng::Seeded& r_rng);
    void spawn_passer(int p_group, const Vector2i& p_center, int64_t p_calendar_turn);
    int venue_at(int p_chunk_x, int p_chunk_y);
    void update_venues(int64_t p_calendar_turn, const Vector2i& p_center);
    void tend_venue(uint64_t p_key, LoadedVenue& r_loaded, const Vector3i& p_middle, int64_t p_calendar_turn);
    bool seat_visitors(uint64_t p_key, const Venue& p_venue, const Vector3i& p_middle, int p_count, int64_t p_calendar_turn);
    void walk_in_visitor(uint64_t p_key, const Venue& p_venue, const Vector3i& p_middle, int64_t p_calendar_turn);

public:
    void configure(
        WorldBubble* p_bubble,
        EntityLedger* p_ledger,
        EntityTracker* p_tracker,
        TurnScheduler* p_scheduler,
        PointOfInterestRegistry* p_poi_registry,
        const Pathfinder* p_pathfinder,
        WorldGenerator* p_generator,
        const int* p_world_seed
    );
    void clear();
    void set_screen(const Rect2i& p_screen) { screen = p_screen; }
    bool hidden(const Vector3i& p_position) const;
    void update(int64_t p_calendar_turn, bool p_is_day, const Vector2i& p_player_position, float p_player_time);

    Traveller* get(uint32_t p_entity_id);
    void finish_visit(uint32_t p_entity_id);
    bool find_exit(uint32_t p_entity_id, const Vector3i& p_from, const Vector2i& p_player_position);
    bool try_depart(uint32_t p_entity_id, const Vector3i& p_position);
    void despawn(uint32_t p_entity_id);
    void release(uint32_t p_entity_id);
    bool promote(uint32_t p_entity_id);
};

}

#endif // SPACETRAVELLER_TRAVELLER_DIRECTOR_H

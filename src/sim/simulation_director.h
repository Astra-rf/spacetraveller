#ifndef SPACETRAVELLER_SIMULATION_DIRECTOR_H
#define SPACETRAVELLER_SIMULATION_DIRECTOR_H

#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/vector2i.hpp>
#include <cstdint>
#include <unordered_map>
#include <vector>

#include "sim/simulation_event_sink.h"
#include "sim/game_event.h"
#include "entities/entity.h"
#include "entities/entity_ledger.h"
#include "world/world_bubble.h"
#include "world/turn_scheduler.h"
#include "path/a_star_grid.h"
#include "core/rng.h"
#include "components/ai_controller.h"
#include "components/healing.h"

namespace godot {

struct CombatOutcome;
struct LocomotionData;
struct Intent;
struct ActionResult;
enum class ActionFailure;
struct RaceInfo;
struct JobInfo;
struct ScheduleWindow;
class TileDb;
class EntityTracker;
class PointOfInterestRegistry;
class TravellerDirector;

struct SimulationDirectorDeps {
    EntityLedger* ledger = nullptr;
    EntityTracker* tracker = nullptr;
    WorldBubble* bubble = nullptr;
    AStarGridPathfinder* pathfinder = nullptr;
    TurnScheduler* scheduler = nullptr;
    ISimulationEventSink* sink = nullptr;
    IGameEventListener* event_listener = nullptr;
    PointOfInterestRegistry* poi_registry = nullptr;
    TravellerDirector* travellers = nullptr;
    uint32_t player_entity_id = PLAYER_ENTITY_ID;
    const int* world_seed = nullptr;
};

class SimulationDirector {
    friend class NpcTurnProcessor;
public:
    SimulationDirector() = default;

    void configure(const SimulationDirectorDeps& deps);

    float submit_player_intent(int intent_type, int target_x, int target_y, const String& param);
    float submit_player_targeted_attack(uint32_t target_id, const String& attack_id, int body_part_index);
    float submit_player_change_z(int delta);
    bool submit_pickup(uint32_t entity_id, const Vector2i& pos, const String& item_id, int amount);
    void process_game_turn(float current_time);
    void set_calendar_turn(int64_t calendar_turn, float sim_time);
    int schedule_window(const JobInfo& job, const AIData& ai, float sim_time) const;
    std::vector<Vector3i> find_schedule_spots(
        const Entity& entity,
        const AIData& ai,
        const Array& roles,
        const ScheduleWindow& window) const;
    Dictionary get_player_crafting_status(
        const String& recipe_id,
        const Dictionary& context = Dictionary()) const;
    bool start_player_crafting(
        const String& recipe_id,
        const Dictionary& context = Dictionary());
    bool start_player_wait(float seconds);
    bool start_player_sleep();
    // Tends one body part after the other for as long as there is something to tend and to tend it with.
    bool start_player_tending(const String& item_id);
    // What tending with this item would do now.
    Dictionary get_player_tending_status(const String& item_id) const;
    // Seconds until the entity dies of its bleeding, or below 0 if the bleeding stops in time.
    float get_bleed_out_time(uint32_t entity_id) const;
    void process_player_activity_batch();
    bool request_activity_interruption(const String& interruption_id, uint32_t source_entity = UINT32_MAX);
    bool resolve_player_activity_interruption(const String& resolution);
    Dictionary get_player_activity() const;
    bool has_player_activity() const;
    // A slow step passes in parts, so that the time it takes can be seen.
    bool is_player_step_running() const { return player_step.running; }
    void advance_player_step(float seconds);
    // How far time has passed for the player.
    float get_player_time() const;
    // The nearest threat the player can see, or nothing.
    Dictionary get_visible_threat() const;
    // The nearest visible threat that is news to the player, or nothing. All of them are known from then on.
    Dictionary notice_new_threats();
    void restore_player_activity();

    bool submit_player_drop(const String& item_id, int amount);
    bool submit_player_wield(const String& item_id);
    bool submit_player_unwield(const String& slot_name);
    bool submit_player_wear(const String& item_id);
    bool submit_player_remove_clothing(const String& item_id);
    String get_player_movement_mode() const;
    bool set_player_movement_mode(const String& mode_id, const String& reason = "selected");
    bool toggle_player_run();
    Array get_player_movement_mode_options() const;
    float get_entity_effective_movement_speed(uint32_t entity_id) const;

    Array find_path(const Vector2i& start, const Vector2i& goal);
    Array request_player_path(const Vector2i& start, const Vector2i& goal);
    bool entity_is_hostile_to(uint32_t entity_id, uint32_t target_id) const;
    bool can_interact_with_entity(uint32_t entity_id) const;
    bool set_entity_relation(uint32_t entity_id, uint32_t target_id, const String& relation);
    String get_entity_relation(uint32_t entity_id, uint32_t target_id) const;
    bool start_entity_follow(uint32_t entity_id);
    bool set_entity_behavior(uint32_t entity_id, const String& state, uint32_t target_id);
    String get_entity_behavior_state(uint32_t entity_id) const;
    uint32_t get_entity_behavior_target(uint32_t entity_id) const;
    Array get_player_attack_options(uint32_t target_id);
    Array get_entity_targetable_body_parts(uint32_t entity_id) const;
    Array get_player_targetable_body_parts(
        uint32_t target_id,
        const String& attack_id);

private:
    Array find_path_with_flags(const Vector2i& start, const Vector2i& goal, uint32_t flags);
    Vector2i entity_chunk(uint32_t entity_id) const;
    CombatOutcome resolve_entity_attack(
        uint32_t attacker_id,
        uint32_t defender_id,
        const String& attack_id = String(),
        int body_part_index = -1
    );
    bool plan_player_intent(Intent& intent);
    ActionResult resolve_player_action(const Intent& intent, Entity& entity, LocomotionData& loco);
    ActionResult resolve_player_attack(const Intent& intent);
    ActionResult resolve_player_smash(const Intent& intent, Entity& entity, LocomotionData& loco);
    ActionResult resolve_player_basic_action(const Intent& intent, Entity& entity, LocomotionData& loco);
    ActionResult resolve_player_pickup(const Intent& intent);
    ActionResult resolve_pickup(uint32_t entity_id, const Intent& intent);
    bool finish_player_action(const ActionResult& result, float base_time, const Vector2i& old_pos, int old_z);
    Rng::Seeded action_rng_for(uint32_t entity_id, const Vector2i& target, Rng::Stream stream) const;
    float resolve_attack(
        uint32_t attacker_id,
        uint32_t defender_id,
        bool is_player,
        const String& attack_id = String(),
        int body_part_index = -1
    );
    void notify_attack(uint32_t attacker_id, uint32_t defender_id);
    float execute_player_intent(Intent intent);
    void handle_entity_death(uint32_t entity_id, const String& cause, uint32_t killer_id);
    bool finish_entity_action(
        uint32_t entity_id,
        float cost,
        float base_time,
        float stamina_cost = 0.0f,
        float stamina_recovery_multiplier = 1.0f
    );
    void emit_movement_if_needed(uint32_t entity_id, const Vector2i& old_pos);
    float movement_action_cost(uint32_t entity_id, float base_cost, const LocomotionData& loco) const;
    float entity_moving_capacity(uint32_t entity_id) const;
    float entity_physiology_action_speed(uint32_t entity_id) const;
    float entity_pain_floor(uint32_t entity_id) const;
    float entity_effective_pain(uint32_t entity_id) const;
    void reconcile_entity_physiology(uint32_t entity_id);
    void emit_player_action_failure(ActionFailure failure) const;
    bool can_player_run() const;
    void force_player_walk_if_exhausted();
    void apply_attack_effects(uint32_t attacker_id, uint32_t defender_id, const CombatOutcome& atk);
    void advance_entity_time(
        uint32_t entity_id,
        float dt,
        float physiology_recovery_multiplier = 1.0f);
    bool settle_entity_time(uint32_t entity_id, float event_time);
    void force_entity_prone(uint32_t entity_id, const String& reason);
    float entity_base_damage(uint32_t entity_id) const;
    float entity_combat_skill(uint32_t entity_id) const;
    String entity_faction(uint32_t entity_id) const;
    Rng::Seeded combat_rng_for(uint32_t attacker_id, uint32_t defender_id) const;
    const RaceInfo* get_race_info(uint32_t entity_id) const;
    static uint64_t entity_rng_salt(const Entity* entity, uint32_t entity_id);
    Entity* prepare_player_activity_start();
    ActivityData& create_player_activity(const String& type, float total_time, const Entity& player);
    void launch_player_activity(ActivityData& activity, const Dictionary& extra = Dictionary());
    void schedule_next_activity_work(ActivityData& activity);
    void emit_activity_checkpoint(ActivityData& activity);
    void emit_activity_interrupted(ActivityData& activity);
    void cancel_player_activity(const String& reason, bool restore_menu = true);
    int distance_to_player(uint32_t entity_id) const;
    bool is_visible_threat(uint32_t entity_id) const;
    std::vector<uint32_t> find_visible_threats() const;
    String threat_name(uint32_t entity_id) const;
    Dictionary describe_threat(uint32_t entity_id) const;
    bool mark_threat_seen(uint32_t entity_id, float time);
    void notice_threat(const ActivityData& activity, uint32_t entity_id);
    void complete_player_activity();
    bool is_rested_sleep(const ActivityData& activity) const;
    struct SleepSpot {
        String tile_id;
        String surface;
        int comfort = 0;
        int light_penalty = 0;
    };
    SleepSpot sleep_spot_at(const Entity& player) const;
    bool rolls_fall_asleep(const Entity& player, const SleepSpot& spot) const;
    void fall_asleep(ActivityData& activity);
    Dictionary crafting_context_from_activity(const ActivityData& activity) const;
    bool crafting_station_matches(const ActivityData& activity) const;
    bool validate_crafting_requirements(
        const String& recipe_id,
        const Dictionary& context = Dictionary()) const;
    bool complete_crafting(
        const String& recipe_id,
        const Dictionary& context,
        Dictionary& completion);
    float player_tend_quality(const String& item_id) const;
    bool aim_tending(ActivityData& activity) const;
    void finish_tending(const ActivityData& activity);
    RestKind rest_kind(uint32_t entity_id) const;
    bool finish_short_player_action();
    bool is_player_busy() const { return player_step.running || has_player_activity(); }
    struct PlayerStep {
        bool running = false;
        float time = 0.0f;
        float end = 0.0f;
    };
    PlayerStep player_step;
    bool processing_activity_batch = false;
    struct SeenThreat {
        float last_seen = 0.0f;
        bool close = false;
    };
    // The threats the player knows of during the current activity.
    std::unordered_map<uint32_t, SeenThreat> seen_threats;
    // When the player last saw each threat they were told of outside of activities.
    std::unordered_map<uint32_t, float> known_threats;
    bool threats_in_view = false;
    int64_t calendar_anchor_turn = 0;
    float calendar_anchor_time = 0.0f;

    SimulationDirectorDeps d;
};

}

#endif // SPACETRAVELLER_SIMULATION_DIRECTOR_H

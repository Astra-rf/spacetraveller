#include "ai_controller.h"

#include "locomotion.h"
#include "entities/entity.h"
#include "path/path_result.h"

#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {

constexpr int FOLLOW_RADIUS = 2;

int chebyshev_distance(const Vector2i& a, const Vector2i& b) {
    return std::max(std::abs(a.x - b.x), std::abs(a.y - b.y));
}

bool is_adjacent(const Vector2i& a, const Vector2i& b) {
    return a != b && chebyshev_distance(a, b) <= 1;
}

Intent move_toward(
    AIData& ai,
    LocomotionData& loco,
    const AIContext& ctx,
    const Vector2i& goal,
    int goal_radius
) {
    const Vector2i self_pos(ctx.self.x, ctx.self.y);
    goal_radius = std::max(0, goal_radius);
    if (chebyshev_distance(self_pos, goal) <= goal_radius) {
        Locomotion::clear_path(loco);
        ai.blocked_move_count = 0;
        return Intent{};
    }

    Vector2i next;
    if (Locomotion::peek_next_step(loco, next)) {
        const bool endpoint_valid = chebyshev_distance(loco.path_goal, goal) <= goal_radius;
        if (endpoint_valid && is_adjacent(self_pos, next) && ctx.can_enter_terrain(next)) {
            return Intent{IntentType::MOVE, next};
        }
        Locomotion::clear_path(loco);
    }

    if (ai.path_retry_countdown > 0) {
        --ai.path_retry_countdown;
        return Intent{};
    }

    PathResult result = ctx.find_path(self_pos, goal, goal_radius);
    if (!result.found || result.waypoints.empty()) {
        ai.path_retry_countdown = UtilityFunctions::randi_range(2, 4);
        return Intent{};
    }

    const Vector2i endpoint = result.waypoints.back();
    Locomotion::set_path(loco, result.waypoints, endpoint, goal_radius);
    ai.path_retry_countdown = 0;
    if (Locomotion::peek_next_step(loco, next)) {
        return Intent{IntentType::MOVE, next};
    }
    return Intent{};
}

Vector2i pick_wander_target(const AIData& ai, const Entity& self, const AIContext& ctx) {
    const int radius = std::max(1, static_cast<int>(ai.wander_radius));
    for (int attempt = 0; attempt < 8; ++attempt) {
        const Vector2i candidate(
            ai.home_position.x + UtilityFunctions::randi_range(-radius, radius),
            ai.home_position.y + UtilityFunctions::randi_range(-radius, radius)
        );
        if (candidate != Vector2i(self.x, self.y) && ctx.can_enter_terrain(candidate)) {
            return candidate;
        }
    }
    return Vector2i(self.x, self.y);
}

Intent flee_locally(AIData& ai, LocomotionData& loco, const AIContext& ctx) {
    static const Vector2i directions[] = {
        Vector2i(0, -1), Vector2i(1, -1), Vector2i(1, 0), Vector2i(1, 1),
        Vector2i(0, 1), Vector2i(-1, 1), Vector2i(-1, 0), Vector2i(-1, -1)
    };

    Locomotion::clear_path(loco);
    const Vector2i self_pos(ctx.self.x, ctx.self.y);
    const int current_distance = chebyshev_distance(self_pos, ctx.target_pos);
    Vector2i best = self_pos;
    int best_distance = current_distance;
    const int direction_offset = static_cast<int>(ctx.self.id % 8);
    for (int i = 0; i < 8; ++i) {
        const Vector2i candidate = self_pos + directions[(i + direction_offset) % 8];
        if (!ctx.can_enter_terrain(candidate)) continue;
        const int distance = chebyshev_distance(candidate, ctx.target_pos);
        if (distance > best_distance) {
            best = candidate;
            best_distance = distance;
        }
    }
    return best == self_pos ? Intent{} : Intent{IntentType::MOVE, best};
}

}

AIState AIController::state_from_string(const String& value) {
    const String normalized = value.to_lower();
    if (normalized == "wander") return AIState::WANDER;
    if (normalized == "combat") return AIState::COMBAT;
    if (normalized == "idle") return AIState::IDLE;
    if (normalized == "follow") return AIState::FOLLOW;
    if (normalized == "flee") return AIState::FLEE;
    if (normalized == "guard") return AIState::GUARD;
    return AIState::WANDER;
}

String AIController::state_to_string(AIState value) {
    switch (value) {
        case AIState::WANDER: return "wander";
        case AIState::COMBAT: return "combat";
        case AIState::IDLE: return "idle";
        case AIState::FOLLOW: return "follow";
        case AIState::FLEE: return "flee";
        case AIState::GUARD: return "guard";
    }
    return "wander";
}

bool AIController::is_valid_state_name(const String& value) {
    const String normalized = value.to_lower();
    return normalized == "wander" || normalized == "combat" || normalized == "idle" ||
        normalized == "follow" || normalized == "flee" || normalized == "guard";
}

ReactionPolicy AIController::reaction_policy_from_string(const String& value) {
    const String normalized = value.to_lower();
    if (normalized == "passive") return ReactionPolicy::PASSIVE;
    if (normalized == "timid") return ReactionPolicy::TIMID;
    if (normalized == "aggressive") return ReactionPolicy::AGGRESSIVE;
    if (normalized == "predatory") return ReactionPolicy::PREDATORY;
    return ReactionPolicy::DEFENSIVE;
}

String AIController::reaction_policy_to_string(ReactionPolicy value) {
    switch (value) {
        case ReactionPolicy::PASSIVE: return "passive";
        case ReactionPolicy::TIMID: return "timid";
        case ReactionPolicy::AGGRESSIVE: return "aggressive";
        case ReactionPolicy::PREDATORY: return "predatory";
        case ReactionPolicy::DEFENSIVE: break;
    }
    return "defensive";
}

DownedTargetPolicy AIController::downed_target_policy_from_string(
    const String& value
) {
    return value.to_lower() == "ignore"
        ? DownedTargetPolicy::IGNORE
        : DownedTargetPolicy::CONTINUE;
}

String AIController::downed_target_policy_to_string(
    DownedTargetPolicy value
) {
    return value == DownedTargetPolicy::IGNORE
        ? String("ignore")
        : String("continue");
}

Intent AIController::tick(AIData& ai, LocomotionData& loco, const AIContext& ctx) {
    const Vector2i self_pos(ctx.self.x, ctx.self.y);

    if (ai.state == AIState::COMBAT) {
        if (!ctx.has_target || !ctx.target_same_level) return Intent{};
        if (ctx.target_visible && is_adjacent(self_pos, ctx.target_pos)) {
            Intent attack;
            attack.type = IntentType::ATTACK;
            attack.target = ctx.target_pos;
            attack.entity_target_id = ctx.target_entity_id;
            ai.blocked_move_count = 0;
            return attack;
        }
        if (!ctx.target_visible && self_pos == ctx.target_pos) {
            Locomotion::clear_path(loco);
            return Intent{};
        }
        return move_toward(ai, loco, ctx, ctx.target_pos, ctx.target_visible ? 1 : 0);
    }

    if (ai.state == AIState::FLEE) {
        if (!ctx.has_target) return Intent{};
        return flee_locally(ai, loco, ctx);
    }

    if (ai.state == AIState::FOLLOW) {
        if (!ctx.has_target || !ctx.target_same_level) {
            Locomotion::clear_path(loco);
            return Intent{};
        }
        return move_toward(ai, loco, ctx, ctx.target_pos, FOLLOW_RADIUS);
    }

    if (ai.state == AIState::IDLE || ai.state == AIState::GUARD) {
        return move_toward(ai, loco, ctx, ctx.has_routine_goal ? ctx.routine_goal : ai.home_position, 0);
    }

    if (ai.wait_turns > 0) {
        --ai.wait_turns;
        return Intent{};
    }

    if (ctx.has_routine_goal) {
        return move_toward(ai, loco, ctx, ctx.routine_goal, 0);
    }

    Vector2i wander_goal;
    if (Locomotion::has_path(loco)) {
        wander_goal = loco.path_goal;
    } else {
        if (ai.path_retry_countdown > 0) {
            --ai.path_retry_countdown;
            return Intent{};
        }
        wander_goal = pick_wander_target(ai, ctx.self, ctx);
        if (wander_goal == self_pos) {
            ai.wait_turns = UtilityFunctions::randi_range(2, 4);
            return Intent{};
        }
    }
    return move_toward(ai, loco, ctx, wander_goal, 0);
}

bool AIController::is_sleep_spot(const std::vector<String>& tags) {
    return std::find(tags.begin(), tags.end(), String("sleep")) != tags.end();
}

void AIController::keep_own_bed(const AIData& ai, std::vector<Vector3i>& r_candidates) {
    if (!ai.has_own_bed) return;
    const bool available = std::find(r_candidates.begin(), r_candidates.end(), ai.own_bed) != r_candidates.end();
    r_candidates.clear();
    if (available) r_candidates.push_back(ai.own_bed);
}

void AIController::claim_bed(AIData& ai, const Vector3i& spot, const std::vector<String>& tags) {
    if (ai.has_own_bed || !is_sleep_spot(tags)) return;
    ai.has_own_bed = true;
    ai.own_bed = spot;
}

void AIController::reset_routine(
    AIData& ai,
    bool clear_history,
    int retry_turns
) {
    ai.routine_has_target = false;
    ai.routine_target = Vector3i();
    ai.routine_phase = RoutinePhase::SEEKING;
    ai.routine_dwell_remaining = 0;
    ai.routine_retry_turns = std::max(0, retry_turns);
    ai.routine_failed_attempts = 0;
    if (clear_history) {
        ai.routine_has_last_position = false;
        ai.routine_last_position = Vector3i();
    }
}

Dictionary AIController::serialize(const AIData& data) {
    Dictionary d;
    d["state"] = state_to_string(data.state);
    d["home_state"] = state_to_string(data.home_state);
    d["reaction_policy"] = reaction_policy_to_string(data.reaction_policy);
    Dictionary attack_policy;
    attack_policy["downed_targets"] =
        downed_target_policy_to_string(data.downed_target_policy);
    d["attack_policy"] = attack_policy;
    d["reaction_radius"] = data.reaction_radius;
    d["home_x"] = data.home_position.x;
    d["home_y"] = data.home_position.y;
    if (data.target_entity_id != std::numeric_limits<uint32_t>::max()) {
        d["target_entity_id"] = static_cast<int64_t>(data.target_entity_id);
    }
    if (data.follow_leader_id != std::numeric_limits<uint32_t>::max()) {
        d["follow_leader_id"] = static_cast<int64_t>(data.follow_leader_id);
    }
    if (data.has_last_known_target_position) {
        d["last_known_target_x"] = data.last_known_target_position.x;
        d["last_known_target_y"] = data.last_known_target_position.y;
    }
    d["lost_target_turns"] = data.lost_target_turns;
    d["wander_radius"] = data.wander_radius;
    d["wait_turns"] = data.wait_turns;
    d["forced_reaction"] = data.forced_reaction;
    if (data.has_routine_scope) {
        d["routine_structure_id"] = data.routine_structure_id;
        d["routine_scope_x"] = data.routine_scope_origin.x;
        d["routine_scope_y"] = data.routine_scope_origin.y;
        d["routine_scope_z"] = data.routine_scope_origin.z;
    }
    switch (data.routine_phase) {
        case RoutinePhase::TRAVELLING: d["routine_phase"] = "travelling"; break;
        case RoutinePhase::DWELLING: d["routine_phase"] = "dwelling"; break;
        case RoutinePhase::SEEKING: d["routine_phase"] = "seeking"; break;
    }
    if (data.routine_has_target) {
        d["routine_target_x"] = data.routine_target.x;
        d["routine_target_y"] = data.routine_target.y;
        d["routine_target_z"] = data.routine_target.z;
    }
    if (data.routine_has_last_position) {
        d["routine_last_x"] = data.routine_last_position.x;
        d["routine_last_y"] = data.routine_last_position.y;
        d["routine_last_z"] = data.routine_last_position.z;
    }
    d["routine_dwell_remaining"] = data.routine_dwell_remaining;
    d["routine_retry_turns"] = data.routine_retry_turns;
    d["routine_failed_attempts"] = data.routine_failed_attempts;
    d["schedule_window"] = data.schedule_window;
    d["asleep"] = data.asleep;
    if (data.has_own_bed) {
        d["own_bed_x"] = data.own_bed.x;
        d["own_bed_y"] = data.own_bed.y;
        d["own_bed_z"] = data.own_bed.z;
    }
    return d;
}

void AIController::deserialize(AIData& data, const Dictionary& dict) {
    data.state = state_from_string(String(dict.get("state", "wander")));
    data.home_state = state_from_string(String(dict.get("home_state", "wander")));
    data.reaction_policy = reaction_policy_from_string(String(dict.get("reaction_policy", "defensive")));
    Dictionary attack_policy =
        dict.get("attack_policy", Dictionary());
    data.downed_target_policy = downed_target_policy_from_string(
        String(attack_policy.get("downed_targets", "continue")));
    data.reaction_radius = std::max(1, static_cast<int>(dict.get("reaction_radius", 12)));
    data.home_position = Vector2i(
        static_cast<int>(dict.get("home_x", 0)),
        static_cast<int>(dict.get("home_y", 0))
    );
    data.target_entity_id = std::numeric_limits<uint32_t>::max();
    const int64_t target_id = static_cast<int64_t>(dict.get("target_entity_id", static_cast<int64_t>(-1)));
    if (target_id >= 0 && target_id <= static_cast<int64_t>(std::numeric_limits<uint32_t>::max())) {
        data.target_entity_id = static_cast<uint32_t>(target_id);
    }
    data.follow_leader_id = std::numeric_limits<uint32_t>::max();
    const int64_t leader_id = static_cast<int64_t>(dict.get("follow_leader_id", static_cast<int64_t>(-1)));
    if (leader_id >= 0 && leader_id <= static_cast<int64_t>(std::numeric_limits<uint32_t>::max())) {
        data.follow_leader_id = static_cast<uint32_t>(leader_id);
    }
    data.has_last_known_target_position = dict.has("last_known_target_x") && dict.has("last_known_target_y");
    data.last_known_target_position = Vector2i(
        static_cast<int>(dict.get("last_known_target_x", 0)),
        static_cast<int>(dict.get("last_known_target_y", 0))
    );
    data.lost_target_turns = std::max(0, static_cast<int>(dict.get("lost_target_turns", 0)));
    data.wander_radius = static_cast<float>(static_cast<double>(dict.get("wander_radius", 4.0)));
    data.wait_turns = std::max(0, static_cast<int>(dict.get("wait_turns", 0)));
    data.forced_reaction = static_cast<bool>(dict.get("forced_reaction", false));
    data.has_routine_scope = dict.has("routine_structure_id")
        && dict.has("routine_scope_x")
        && dict.has("routine_scope_y")
        && dict.has("routine_scope_z");
    data.routine_structure_id = String(dict.get("routine_structure_id", ""));
    data.routine_scope_origin = Vector3i(
        static_cast<int>(dict.get("routine_scope_x", 0)),
        static_cast<int>(dict.get("routine_scope_y", 0)),
        static_cast<int>(dict.get("routine_scope_z", 0))
    );
    const String routine_phase = String(dict.get("routine_phase", "seeking"));
    data.routine_phase = routine_phase == "travelling"
        ? RoutinePhase::TRAVELLING
        : (routine_phase == "dwelling" ? RoutinePhase::DWELLING : RoutinePhase::SEEKING);
    data.routine_has_target = dict.has("routine_target_x")
        && dict.has("routine_target_y")
        && dict.has("routine_target_z");
    data.routine_target = Vector3i(
        static_cast<int>(dict.get("routine_target_x", 0)),
        static_cast<int>(dict.get("routine_target_y", 0)),
        static_cast<int>(dict.get("routine_target_z", 0))
    );
    data.routine_has_last_position = dict.has("routine_last_x")
        && dict.has("routine_last_y")
        && dict.has("routine_last_z");
    data.routine_last_position = Vector3i(
        static_cast<int>(dict.get("routine_last_x", 0)),
        static_cast<int>(dict.get("routine_last_y", 0)),
        static_cast<int>(dict.get("routine_last_z", 0))
    );
    data.routine_dwell_remaining = std::max(0, static_cast<int>(dict.get("routine_dwell_remaining", 0)));
    data.routine_retry_turns = std::max(0, static_cast<int>(dict.get("routine_retry_turns", 0)));
    data.routine_failed_attempts = std::max(0, static_cast<int>(dict.get("routine_failed_attempts", 0)));
    data.schedule_window = static_cast<int>(dict.get("schedule_window", -1));
    data.asleep = static_cast<bool>(dict.get("asleep", false));
    data.has_own_bed = dict.has("own_bed_x");
    data.own_bed = Vector3i(
        static_cast<int>(dict.get("own_bed_x", 0)),
        static_cast<int>(dict.get("own_bed_y", 0)),
        static_cast<int>(dict.get("own_bed_z", 0))
    );
    data.calm_scan_countdown = 0;
    data.blocked_move_count = 0;
    data.path_retry_countdown = 0;
}

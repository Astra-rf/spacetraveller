#include "entity_factory.h"
#include "entity_ledger.h"
#include "entity_pool.h"
#include "entity_tracker.h"
#include "world/world_bubble.h"
#include "world/turn_scheduler.h"
#include "world/entity_lifecycle.h"
#include "data/race_db.h"
#include "data/job_db.h"
#include "data/person_class_db.h"
#include "data/name_db.h"
#include "core/rng.h"
#include "core/sprite_list.h"
#include "components/locomotion.h"
#include "components/ai_controller.h"
#include "components/equipment.h"

#include <cstdlib>
#include <algorithm>

using namespace godot;

namespace {

const char* PLAYER_CLASS = "hero";

void choose_gender_looks_and_clothes(uint32_t id, const RaceInfo& race, const PersonClassInfo* person, const Dictionary& outfits, const Vector2i& pos, int world_seed, uint64_t salt, EntityLedger& ledger) {
    const auto roll = [&](Rng::Stream stream) {
        return salt == 0
            ? Rng::at(static_cast<uint32_t>(world_seed), pos, stream)
            : Rng::at(static_cast<uint32_t>(world_seed), pos, stream, salt);
    };
    // Some outfits are only for one gender
    const Array genders = outfits.is_empty() ? race.genders : outfits.keys();
    Rng::Seeded gender_rng = roll(Rng::GENDER);
    const String gender = genders[gender_rng.range(0, static_cast<int>(genders.size()) - 1)];
    ledger.gender[id] = gender;
    Rng::Seeded looks_rng = roll(Rng::APPEARANCE);
    Appearance::randomize(ledger.appearance_data[id], race, person, gender, looks_rng);

    const Array choices = outfits.get(gender, Array());
    if (choices.is_empty()) return;
    const Variant choice = Appearance::pick(choices, looks_rng);
    const Array items = choice.get_type() == Variant::ARRAY ? Array(choice) : Array::make(choice);
    for (int i = 0; i < items.size(); ++i) {
        Clothing::equip_item(ledger.clothing_data[id], ledger.anatomy_data[id], items[i]);
    }
}

}

uint32_t EntityFactory::create_player(const String& race_id, const Vector2i& pos, int world_seed,
                                      EntityLedger& ledger, EntityTracker& tracker, WorldBubble& bubble, TurnScheduler& scheduler) {
    RaceDb* race_db = RaceDb::get_singleton();
    if (!race_db) return EntityPool::PLAYER_ID;

    const Vector2i atlas = SpriteList::find("entities", "player");
    uint32_t id = ledger.spawn_player(pos, static_cast<uint16_t>(atlas.x), static_cast<uint16_t>(atlas.y));

    LocomotionData& loco = ledger.locomotion_data[id];
    Locomotion::init(loco, MovementTuning::PLAYER_BASE_SPEED);

    ledger.combat_style[id] = "default";

    const RaceInfo* race = race_db->get_race_info(race_id);
    if (race && !race->genders.is_empty()) {
        choose_gender_looks_and_clothes(id, *race, PersonClassDb::get_singleton()->get_info(PLAYER_CLASS), Dictionary(), pos, world_seed, 0, ledger);
        ledger.find_sprite(id);
    }

    if (!EntityLifecycle::activate_entity(id, pos, 0.0f, ledger, tracker, bubble, scheduler)) {
        ledger.destroy_entity(id);
        return EntityPool::INVALID_ID;
    }
    return id;
}

uint32_t EntityFactory::create_npc(const String& race_id, const Vector2i& pos, int world_seed,
                                    EntityLedger& ledger, EntityTracker& tracker, WorldBubble& bubble, TurnScheduler& scheduler) {
    SpawnOverrides overrides;
    return create_npc(race_id, pos, world_seed, ledger, tracker, bubble, scheduler, overrides, 0.0f);
}

uint32_t EntityFactory::create_npc(const String& race_id, const Vector2i& pos, int world_seed,
                                    EntityLedger& ledger, EntityTracker& tracker, WorldBubble& bubble, TurnScheduler& scheduler,
                                    const SpawnOverrides& overrides,
                                    float p_initial_turn_time) {
    RaceDb* race_db = RaceDb::get_singleton();
    if (!race_db) return EntityPool::INVALID_ID;

    const RaceInfo* race = race_db->get_race_info(race_id);
    if (!race) return EntityPool::INVALID_ID;

    bool sapient = race_db->has_tag(race_id, "SAPIENT");
    Rng::Seeded profile_rng = overrides.identity_salt == 0
        ? Rng::at(static_cast<uint32_t>(world_seed), pos, Rng::LOOT)
        : Rng::at(static_cast<uint32_t>(world_seed), pos, Rng::LOOT, overrides.identity_salt);
    JobDb* job_db = JobDb::get_singleton();
    const JobInfo* job_info = nullptr;
    if (job_db && !overrides.job.is_empty()) {
        job_info = job_db->get_job_info(overrides.job);
    }
    String job = overrides.job;
    if (!job_info && job_db) {
        if (!job.is_empty()) job_info = job_db->get_job_info(job);
    }

    String person_class = race->person_class;
    if (job_info && !job_info->person_class.is_empty()) person_class = job_info->person_class;
    if (!overrides.person_class.is_empty()) person_class = overrides.person_class;

    const Vector2i atlas = SpriteList::find_creature(race_id, job);

    uint32_t id = ledger.spawn_entity(pos, bubble.get_active_z(), static_cast<uint16_t>(atlas.x), static_cast<uint16_t>(atlas.y), race_id);
    if (id == EntityPool::INVALID_ID) return id;

    LocomotionData& loco = ledger.locomotion_data[id];
    Locomotion::init(loco, race->speed);

    ledger.combat_style[id] = race->combat_style;

    if (!race->genders.is_empty()) {
        const PersonClassInfo* person = PersonClassDb::get_singleton()->get_info(person_class);
        const bool job_clothes = job_info && job_info->outfits.get_type() == Variant::DICTIONARY;
        const Dictionary outfits = job_clothes ? Dictionary(job_info->outfits) : person ? person->outfits : Dictionary();
        choose_gender_looks_and_clothes(id, *race, person, outfits, pos, world_seed, overrides.identity_salt, ledger);

        NameDb* name_db = NameDb::get_singleton();
        if (name_db) {
            Rng::Seeded name_rng = overrides.identity_salt == 0
                ? Rng::at(static_cast<uint32_t>(world_seed), pos, Rng::NAME)
                : Rng::at(static_cast<uint32_t>(world_seed), pos, Rng::NAME, overrides.identity_salt);
            String full_name = name_db->generate(race_id, ledger.gender[id], name_rng);
            if (!full_name.is_empty()) ledger.entity_name[id] = full_name;
        }
    }

    if (job_info && !job_info->weapons.is_empty()) {
        Rng::Seeded weapon_rng = overrides.identity_salt == 0
            ? Rng::at(static_cast<uint32_t>(world_seed), pos, Rng::WEAPON)
            : Rng::at(static_cast<uint32_t>(world_seed), pos, Rng::WEAPON, overrides.identity_salt);
        Equipment::equip(ledger.equipment_data[id], Equipment::MAIN_HAND_SLOT, Appearance::pick(job_info->weapons, weapon_rng));
    }

    if (sapient) {
        ledger.init_relationship(id);

        ledger.init_social_profile(id, job, overrides.dialogue_id);

        SocialProfileData& profile = ledger.social_profiles[id];
        profile.person_class = person_class;
        if (!overrides.traits.is_empty()) {
            for (int i = 0; i < overrides.traits.size(); i++) {
                profile.traits.push_back(String(overrides.traits[i]));
            }
        } else if (job_info) {
            for (const String& trait : job_info->traits) {
                profile.traits.push_back(trait);
            }
        }

        if (!overrides.context_tags.is_empty()) {
            for (int i = 0; i < overrides.context_tags.size(); i++) {
                profile.context_tags.push_back(String(overrides.context_tags[i]));
            }
        } else if (job_info) {
            for (const String& tag : job_info->context_tags) {
                profile.context_tags.push_back(tag);
            }
        }
        profile.context_tags.append_array(overrides.extra_roles);

        if (profile.traits.is_empty()) {
            profile.traits.push_back(profile_rng.chance(0.5f) ? String("wary") : String("plainspoken"));
        }
    }

    AIData& ai = ledger.ai_data[id];
    String faction = race->faction.is_empty() ? String("unaffiliated") : race->faction;
    String reaction_policy = race->reaction_policy;
    int reaction_radius = race->reaction_radius;
    String default_ai_state = "wander";

    if (job_info) {
        if (!job_info->faction.is_empty()) faction = job_info->faction;
        if (!job_info->reaction_policy.is_empty()) reaction_policy = job_info->reaction_policy;
        if (job_info->reaction_radius > 0) reaction_radius = job_info->reaction_radius;
        if (!job_info->default_ai_state.is_empty()) {
            default_ai_state = job_info->default_ai_state;
        }
    }

    if (!overrides.faction.is_empty()) faction = overrides.faction;
    if (!overrides.reaction_policy.is_empty()) reaction_policy = overrides.reaction_policy;
    if (overrides.reaction_radius > 0) reaction_radius = overrides.reaction_radius;
    ledger.allegiance_data[id].faction_id = faction.to_lower();
    ai.reaction_policy = AIController::reaction_policy_from_string(reaction_policy);
    const bool has_job_attack_override = job_info &&
        !job_info->downed_target_policy.is_empty();
    const bool has_spawn_attack_override =
        !overrides.downed_target_policy.is_empty();
    ai.downed_target_policy =
        AIController::resolve_downed_target_policy(
            AIController::downed_target_policy_from_string(
                race->downed_target_policy),
            has_job_attack_override,
            AIController::downed_target_policy_from_string(
                has_job_attack_override
                    ? job_info->downed_target_policy
                    : String()),
            has_spawn_attack_override,
            AIController::downed_target_policy_from_string(
                overrides.downed_target_policy));
    ai.reaction_radius = std::max(1, reaction_radius);
    ai.state = AIController::state_from_string(
        overrides.ai_state.is_empty() ? default_ai_state : overrides.ai_state
    );
    ai.home_state = ai.state;
    ai.home_position = pos;
    ai.wander_radius = 4.0f;
    ai.calm_scan_countdown = 0;
    ledger.find_sprite(id);

    if (!EntityLifecycle::activate_entity(id, pos, p_initial_turn_time, ledger, tracker, bubble, scheduler)) {
        ledger.destroy_entity(id);
        return EntityPool::INVALID_ID;
    }
    return id;
}

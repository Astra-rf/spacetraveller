#include "healing.h"

#include "anatomy.h"
#include "effects.h"
#include "health.h"
#include <algorithm>

using namespace godot;

namespace {

float untended_severity(const BodyPart& part) {
    float total = 0.0f;
    for (const Wound& wound : part.wounds) {
        if (!wound.is_tended()) total += wound.severity;
    }
    return total;
}

}

void Healing::recover(
    AnatomyData& anatomy,
    HealthData& health,
    const EffectsData* effects,
    float seconds,
    RestKind rest,
    std::vector<int>* healed_parts
) {
    if (seconds <= 0.0f || !health.alive) return;
    const float days = seconds / HealingTuning::SECONDS_PER_DAY;
    const float scale = Anatomy::get_scale(anatomy);

    if (health.current_blood < health.max_blood && (!effects || Effects::total_bleed(*effects) <= 0.0f)) {
        Health::restore_blood(health, health.max_blood * HealingTuning::BLOOD_PER_DAY * days);
    }

    std::vector<Wound*> open;
    int tended = 0;
    for (BodyPart& part : anatomy.parts) {
        for (Wound& wound : part.wounds) {
            open.push_back(&wound);
            if (wound.is_tended()) ++tended;
        }
    }
    if (open.empty()) return;

    if (tended > 0) {
        const float share = days * scale / static_cast<float>(tended);
        for (Wound* wound : open) {
            if (!wound->is_tended()) continue;
            wound->severity -= share * (HealingTuning::TENDED_MIN_POINTS_PER_DAY + wound->tend_quality *
                (HealingTuning::TENDED_MAX_POINTS_PER_DAY - HealingTuning::TENDED_MIN_POINTS_PER_DAY));
        }
    }

    float points = HealingTuning::POINTS_PER_DAY;
    if (rest == RestKind::GROUND) points += HealingTuning::GROUND_REST_POINTS_PER_DAY;
    if (rest == RestKind::BED) points += HealingTuning::BED_REST_POINTS_PER_DAY;
    points *= days * scale;
    // What a small wound does not need goes to the bigger ones.
    std::sort(open.begin(), open.end(), [](const Wound* a, const Wound* b) { return a->severity < b->severity; });
    for (size_t i = 0; i < open.size(); ++i) {
        const float used = std::min(std::max(0.0f, open[i]->severity), points / static_cast<float>(open.size() - i));
        open[i]->severity -= used;
        points -= used;
    }

    Anatomy::close_healed_wounds(anatomy, healed_parts);
}

bool Healing::needs_tending(const AnatomyData& anatomy, const EffectsData* effects, int part) {
    if (part < 0 || part >= static_cast<int>(anatomy.parts.size())) return false;
    return untended_severity(anatomy.parts[part]) > 0.0f || (effects && Effects::part_bleed(*effects, part) > 0.0f);
}

std::vector<int> Healing::find_parts_to_tend(const AnatomyData& anatomy, const EffectsData* effects) {
    struct Candidate {
        int part;
        float bleed;
        float severity;
    };
    std::vector<Candidate> candidates;
    for (int i = 0; i < static_cast<int>(anatomy.parts.size()); ++i) {
        if (!needs_tending(anatomy, effects, i)) continue;
        candidates.push_back({ i, effects ? Effects::part_bleed(*effects, i) : 0.0f, untended_severity(anatomy.parts[i]) });
    }
    std::stable_sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) {
        return a.bleed != b.bleed ? a.bleed > b.bleed : a.severity > b.severity;
    });
    std::vector<int> parts;
    for (const Candidate& candidate : candidates) parts.push_back(candidate.part);
    return parts;
}

void Healing::tend(AnatomyData& anatomy, EffectsData* effects, int part, float quality) {
    if (part < 0 || part >= static_cast<int>(anatomy.parts.size())) return;
    for (Wound& wound : anatomy.parts[part].wounds) {
        if (!wound.is_tended()) wound.tend_quality = std::clamp(quality, 0.0f, 1.0f);
    }
    if (effects) Effects::stop_bleed(*effects, part);
}

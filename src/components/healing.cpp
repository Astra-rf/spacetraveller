#include "healing.h"

#include "anatomy.h"
#include "effects.h"
#include "health.h"
#include <algorithm>

using namespace godot;

namespace {

bool tend_wound(Wound& wound, float quality) {
    if (wound.is_tended()) return false;
    wound.tend_quality = quality;
    wound.pain *= HealingTuning::TENDED_PAIN;
    return true;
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

std::vector<int> Healing::find_areas_to_tend(const AnatomyData& anatomy, const EffectsData* effects) {
    struct Candidate {
        int area;
        float bleed;
        float severity;
    };
    std::vector<Candidate> candidates;
    for (int i = 0; i < static_cast<int>(anatomy.parts.size()); ++i) {
        const float bleed = effects ? Effects::part_bleed(*effects, i) : 0.0f;
        float severity = 0.0f;
        for (const Wound& wound : anatomy.parts[i].wounds) {
            if (!wound.is_tended()) severity += wound.severity;
        }
        if (bleed <= 0.0f && severity <= 0.0f) continue;
        const int area = Anatomy::get_care_area(anatomy, i);
        auto known = std::find_if(candidates.begin(), candidates.end(), [area](const Candidate& c) { return c.area == area; });
        if (known == candidates.end()) known = candidates.insert(known, { area, 0.0f, 0.0f });
        known->bleed += bleed;
        known->severity += severity;
    }
    std::stable_sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) {
        return a.bleed != b.bleed ? a.bleed > b.bleed : a.severity > b.severity;
    });
    std::vector<int> areas;
    for (const Candidate& candidate : candidates) areas.push_back(candidate.area);
    return areas;
}

bool Healing::tend(AnatomyData& anatomy, EffectsData* effects, int area, float quality) {
    quality = std::clamp(quality, 0.0f, 1.0f);
    bool treated = false;
    std::vector<BodyPart*> parts;
    for (int i = 0; i < static_cast<int>(anatomy.parts.size()); ++i) {
        if (Anatomy::get_care_area(anatomy, i) != area) continue;
        parts.push_back(&anatomy.parts[i]);
        for (Wound& wound : anatomy.parts[i].wounds) {
            if (tend_wound(wound, quality)) treated = true;
        }
        if (effects && Effects::part_bleed(*effects, i) > 0.0f) {
            Effects::stop_bleed(*effects, i);
            treated = true;
        }
    }
    if (treated) {
        for (BodyPart* part : parts) tend_wound(part->stump, quality);
    }
    return treated;
}

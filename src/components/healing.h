#ifndef SPACETRAVELLER_HEALING_H
#define SPACETRAVELLER_HEALING_H

#include <vector>

namespace godot {

struct AnatomyData;
struct EffectsData;
struct HealthData;

enum class RestKind { NONE, GROUND, BED };

// Works like in RimWorld, at twice the speed. The points are shared by all wounds of a body.
namespace HealingTuning {
    inline constexpr float SECONDS_PER_DAY = 86400.0f;
    inline constexpr float POINTS_PER_DAY = 16.0f;
    inline constexpr float GROUND_REST_POINTS_PER_DAY = 8.0f;
    inline constexpr float BED_REST_POINTS_PER_DAY = 16.0f;
    // Tended wounds get these on top, depending on how well they were tended.
    inline constexpr float TENDED_MIN_POINTS_PER_DAY = 8.0f;
    inline constexpr float TENDED_MAX_POINTS_PER_DAY = 24.0f;
    inline constexpr float BLOOD_PER_DAY = 2.0f / 3.0f;
    inline constexpr float TEND_SECONDS = 90.0f;
    inline constexpr float DARK_QUALITY = 0.7f;
    inline constexpr float WORST_HANDS_QUALITY = 0.5f;
    inline constexpr float TENDED_PAIN = 0.77f; // What is left of a wound's pain once tended
}

namespace Healing {
    // Closes wounds and makes new blood. Lists the parts that have become whole again.
    void recover(
        AnatomyData& anatomy,
        HealthData& health,
        const EffectsData* effects,
        float seconds,
        RestKind rest,
        std::vector<int>* healed_parts = nullptr);

    // The areas that need care: the worst bleeding first, then the most hurt.
    std::vector<int> find_areas_to_tend(const AnatomyData& anatomy, const EffectsData* effects);
    // Treats every wound of the area. Returns false if there is none.
    bool tend(AnatomyData& anatomy, EffectsData* effects, int area, float quality);
}

}

#endif // SPACETRAVELLER_HEALING_H

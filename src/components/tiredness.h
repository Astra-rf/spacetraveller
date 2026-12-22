#ifndef SPACETRAVELLER_TIREDNESS_H
#define SPACETRAVELLER_TIREDNESS_H

#include <godot_cpp/variant/dictionary.hpp>
#include <cstdint>

namespace godot {

struct TirednessData {
    float points = 0.0f;
};

enum class TirednessStage : uint8_t {
    Rested,
    Tired,
    VeryTired,
    Exhausted
};

namespace TirednessTuning {
    inline constexpr float POINTS_PER_SECOND = 1.0f / 300.0f;
    inline constexpr float TIRED = 191.0f;
    inline constexpr float VERY_TIRED = 383.0f;
    inline constexpr float EXHAUSTED = 575.0f;
    inline constexpr float MAX = 1000.0f;
    inline constexpr float SLEEP_INTENSITY_STEP_SECONDS = 300.0f;
    inline constexpr int MAX_SLEEP_INTENSITY = 24;
    inline constexpr float MAX_SLEEP_SECONDS = 10.0f * 3600.0f;
    inline constexpr float TRY_SLEEP_SECONDS = 30.0f * 60.0f;
    inline constexpr int FALL_ASLEEP_SPREAD = 8;
    inline constexpr int LIT_SLEEP_PENALTY = 4;
    inline constexpr int BRIGHT_SLEEP_PENALTY = 8;
}

namespace Tiredness {
    void advance(TirednessData& data, float seconds);
    void recover(TirednessData& data, float seconds, float seconds_asleep, float multiplier);
    int sleep_readiness(const TirednessData& data, int comfort);
    void set_points(TirednessData& data, float points);
    TirednessStage get_stage(const TirednessData& data);
    const char* stage_id(TirednessStage stage);
    float accuracy_modifier(const TirednessData& data);
    float speed_multiplier(const TirednessData& data);
    float craft_time_multiplier(const TirednessData& data);
    Dictionary serialize(const TirednessData& data);
    void deserialize(TirednessData& data, const Dictionary& dict);
}

}

#endif // SPACETRAVELLER_TIREDNESS_H

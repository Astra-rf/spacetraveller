#include "tiredness.h"
#include <godot_cpp/variant/variant.hpp>
#include <algorithm>

using namespace godot;

namespace {

struct StagePenalty {
    float accuracy;
    float speed;
    float craft_time;
};

const StagePenalty& penalty_for(TirednessStage stage) {
    static const StagePenalty PENALTIES[] = {
        { 0.0f, 1.0f, 1.0f },
        { 0.0f, 1.0f, 1.0f },
        { -0.02f, 0.95f, 1.1f },
        { -0.04f, 0.9f, 1.25f },
    };
    return PENALTIES[static_cast<int>(stage)];
}

}

void Tiredness::advance(TirednessData& data, float seconds) {
    if (seconds <= 0.0f) return;
    set_points(data, data.points + seconds * TirednessTuning::POINTS_PER_SECOND);
}

void Tiredness::recover(TirednessData& data, float seconds, float seconds_asleep, float multiplier) {
    if (seconds <= 0.0f) return;
    const int intensity = std::min(
        TirednessTuning::MAX_SLEEP_INTENSITY,
        1 + static_cast<int>(seconds_asleep / TirednessTuning::SLEEP_INTENSITY_STEP_SECONDS));
    const float rate = 1.0f + 1.0f / static_cast<float>(TirednessTuning::MAX_SLEEP_INTENSITY + 1 - intensity);
    set_points(data, data.points - seconds * rate * multiplier * TirednessTuning::POINTS_PER_SECOND);
}

int Tiredness::sleep_readiness(const TirednessData& data, int comfort) {
    const int points = static_cast<int>(data.points);
    const int threshold = static_cast<int>(TirednessTuning::TIRED) + 1;
    if (points < threshold) return comfort - (threshold - points) / 4;
    return comfort + (points - threshold + 2) / 16;
}

void Tiredness::set_points(TirednessData& data, float points) {
    data.points = std::clamp(points, 0.0f, TirednessTuning::MAX);
}

TirednessStage Tiredness::get_stage(const TirednessData& data) {
    if (data.points >= TirednessTuning::EXHAUSTED) return TirednessStage::Exhausted;
    if (data.points >= TirednessTuning::VERY_TIRED) return TirednessStage::VeryTired;
    if (data.points >= TirednessTuning::TIRED) return TirednessStage::Tired;
    return TirednessStage::Rested;
}

const char* Tiredness::stage_id(TirednessStage stage) {
    switch (stage) {
        case TirednessStage::Tired: return "tired";
        case TirednessStage::VeryTired: return "very_tired";
        case TirednessStage::Exhausted: return "exhausted";
        default: return "rested";
    }
}

float Tiredness::accuracy_modifier(const TirednessData& data) {
    return penalty_for(get_stage(data)).accuracy;
}

float Tiredness::speed_multiplier(const TirednessData& data) {
    return penalty_for(get_stage(data)).speed;
}

float Tiredness::craft_time_multiplier(const TirednessData& data) {
    return penalty_for(get_stage(data)).craft_time;
}

Dictionary Tiredness::serialize(const TirednessData& data) {
    Dictionary d;
    d["points"] = data.points;
    return d;
}

void Tiredness::deserialize(TirednessData& data, const Dictionary& dict) {
    set_points(data, static_cast<float>(static_cast<double>(dict.get("points", 0.0))));
}

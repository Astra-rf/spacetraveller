#include "physiology.h"

#include "anatomy.h"
#include "combat_math.h"
#include <godot_cpp/variant/variant.hpp>

namespace godot {

PhysiologyUpdate Physiology::update(
    PhysiologyData& data,
    AnatomyData& anatomy,
    float blood_percent,
    float seconds
) {
    const bool was_downed = data.downed;
    Anatomy::fade_pain(anatomy, seconds);
    data.pain = Anatomy::get_pain(anatomy);
    data.consciousness = CombatMath::consciousness(blood_percent, data.pain);
    data.downed = CombatMath::should_be_downed(data.consciousness, was_downed);

    PhysiologyUpdate result;
    result.newly_downed = !was_downed && data.downed;
    result.recovered = was_downed && !data.downed;
    return result;
}

Dictionary Physiology::serialize(const PhysiologyData& data) {
    Dictionary result;
    result["consciousness"] = data.consciousness;
    result["downed"] = data.downed;
    return result;
}

void Physiology::deserialize(
    PhysiologyData& data,
    const Dictionary& dict
) {
    data.consciousness = static_cast<float>(static_cast<double>(
        dict.get("consciousness", 1.0)));
    data.downed = dict.get("downed", false);
}

}

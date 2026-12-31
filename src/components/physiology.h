#ifndef SPACETRAVELLER_PHYSIOLOGY_H
#define SPACETRAVELLER_PHYSIOLOGY_H

#include <godot_cpp/variant/dictionary.hpp>

namespace godot {

struct AnatomyData;

struct PhysiologyData {
    float consciousness = 1.0f;
    float pain = 0.0f;
    bool downed = false;
};

struct PhysiologyUpdate {
    bool newly_downed = false;
    bool recovered = false;
};

namespace Physiology {
    // Lets the pain of the wounds fade over the time that passed and brings consciousness up to date.
    PhysiologyUpdate update(
        PhysiologyData& data,
        AnatomyData& anatomy,
        float blood_percent,
        float seconds = 0.0f);
    Dictionary serialize(const PhysiologyData& data);
    void deserialize(PhysiologyData& data, const Dictionary& dict);
}

}

#endif // SPACETRAVELLER_PHYSIOLOGY_H

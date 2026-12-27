#ifndef SPACETRAVELLER_APPEARANCE_H
#define SPACETRAVELLER_APPEARANCE_H

#include "core/rng.h"
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/vector2i.hpp>
#include <vector>

namespace godot {

struct PersonClassInfo;
struct RaceInfo;
struct WornLook;

struct AppearanceData {
    String hair;
    String beard; // Empty if there is none. Has the color of the hair
    String hair_color;
    String eye_color;

    // Frames of the current tileset, back to front. Empty if this person is drawn as a single sprite.
    std::vector<Vector2i> layers;
};

namespace Appearance {
    Variant pick(const Array& choices, Rng::Seeded& rng); // A choice can be {"pick": ..., "weight": ...} to be rarer than the others, which weigh 1
    void randomize(AppearanceData& data, const RaceInfo& race, const PersonClassInfo* person, const String& gender, Rng::Seeded& rng);
    void find_sprites(AppearanceData& data, const String& body, const WornLook& worn);
    Dictionary serialize(const AppearanceData& data);
    void deserialize(AppearanceData& data, const Dictionary& dict);
}

}

#endif // SPACETRAVELLER_APPEARANCE_H

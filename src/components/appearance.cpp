#include "appearance.h"
#include "clothing.h"
#include "core/sprite_list.h"
#include "data/person_class_db.h"
#include "data/race_db.h"

namespace godot {

static float weight_of(const Variant& choice) {
    return choice.get_type() == Variant::DICTIONARY ? static_cast<float>(Dictionary(choice).get("weight", 1.0f)) : 1.0f;
}

Variant Appearance::pick(const Array& choices, Rng::Seeded& rng) {
    if (choices.is_empty()) return String();
    float total = 0.0f;
    for (int i = 0; i < choices.size(); ++i) total += weight_of(choices[i]);

    float roll = rng.unit() * total;
    int chosen = 0;
    while (chosen < choices.size() - 1 && roll >= weight_of(choices[chosen])) roll -= weight_of(choices[chosen++]);

    const Variant choice = choices[chosen];
    return choice.get_type() == Variant::DICTIONARY ? Dictionary(choice).get("pick", Variant()) : choice;
}

void Appearance::randomize(AppearanceData& data, const RaceInfo& race, const PersonClassInfo* person, const String& gender, Rng::Seeded& rng) {
    data.hair = pick(race.hair_styles.get(gender, Array()), rng);
    data.beard = pick(race.beards.get(gender, Array()), rng);
    if (!person) return;
    data.hair_color = pick(person->hair_colors, rng);
    data.eye_color = pick(person->eye_colors, rng);
}

void Appearance::find_sprites(AppearanceData& data, const String& body, const WornLook& worn) {
    data.layers.clear();
    if (!SpriteList::has("body", body)) return;

    // Hair, beards and clothes can have a frame for wearing them with a hat, and hats one for a style of hair
    const auto add = [&](const String& sheet, const String& name, const String& worn_with = String()) {
        const String fitted = name + String("_") + worn_with;
        const String frame = SpriteList::has(sheet, fitted) ? fitted : name;
        if (SpriteList::has(sheet, frame)) data.layers.push_back(SpriteList::find(sheet, frame));
    };
    const bool hair_shows = !worn.hat_hides.has("hair");
    add("hat_back", worn.hat, data.hair);
    if (hair_shows) add(String("hair_back_") + data.hair_color, data.hair, worn.hat_fit);
    add("body", body);
    add("clothing", worn.outfit, worn.hat_fit);
    if (hair_shows) add(String("hair_") + data.hair_color, data.hair, worn.hat_fit);
    if (!worn.hat_hides.has("beard")) add(String("beard_") + data.hair_color, data.beard, worn.hat_fit);
    add(String("eyes_") + data.eye_color, body);
    add("hat", worn.hat, data.hair);
}

Dictionary Appearance::serialize(const AppearanceData& data) {
    Dictionary dict;
    dict["hair"] = data.hair;
    dict["beard"] = data.beard;
    dict["hair_color"] = data.hair_color;
    dict["eye_color"] = data.eye_color;
    return dict;
}

void Appearance::deserialize(AppearanceData& data, const Dictionary& dict) {
    data.hair = dict.get("hair", "");
    data.beard = dict.get("beard", "");
    data.hair_color = dict.get("hair_color", "");
    data.eye_color = dict.get("eye_color", "");
}

}

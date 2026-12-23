#include "world/overmap/overmap_names.h"

#include "world/overmap/overmap_noise.h"

#include <vector>

namespace overmap {

namespace {

using Words = std::vector<const char*>;

struct Parts {
    Words first, last, ford, river, coast, mouth, hill;
};

const Parts& parts(NameFlavour p_flavour) {
    static const Parts temperate{
        {"Oak", "Ash", "Elm", "Thorn", "Harrow", "Wend", "Alder", "Brack", "Stan", "Win", "Ald", "Hart", "Raven", "Wood", "Mill",
            "Kings", "East", "West", "Nor", "Sutt", "Cold", "Fair", "Long", "Red", "White", "Black", "Holm", "Bram", "Wick", "Marl",
            "Hazel", "Lang", "Wolf", "Swan", "Barrow", "Green"},
        {"ton", "ham", "bury", "wick", "stead", "ley", "field", "worth", "by", "thorpe"},
        {"ford", "bridge"}, {"brook", "well", "bourne"}, {"haven", "port", "cliff"}, {"mouth"}, {"don", "down", "hurst"}};
    static const Parts cold{
        {"Skar", "Frost", "Ulf", "Hrafn", "Grim", "Stor", "Iss", "Vind", "Bjorn", "Hvit", "Sten", "Thor", "Kald", "Orm", "Ragn",
            "Svart", "Eld", "Norr"},
        {"heim", "gard", "stad", "by", "hall", "vall"},
        {"vad"}, {"elv", "foss"}, {"vik", "nes", "havn"}, {"os"}, {"berg", "fell"}};
    static const Parts dry{
        {"Tam", "Zar", "Kher", "Sam", "Ash", "Bal", "Qar", "Mir", "Dur", "Naz", "Yaz", "Sah", "Kas", "Tel", "Rash", "Hal"},
        {"ara", "esh", "abad", "una", "iram", "azin", "oud", "ishan"},
        {"iqat"}, {"inar", "uwad"}, {"amar", "usa"}, {"amar"}, {"aqal", "ajir"}};
    static const Parts tropical{
        {"Ka", "Ma", "Tu", "Ili", "Sa", "Wa", "Nga", "Lo", "Ta", "Ra", "Oru", "Pa", "Chi", "Yo"},
        {"lanta", "mbari", "tuko", "rongo", "wani", "mbala", "zuri", "kele", "tampa", "noko"},
        {"vuko"}, {"mto", "luba"}, {"pwani", "moana"}, {"moana"}, {"lima", "tepe"}};
    static const Parts stronghold{
        {"Crow", "Black", "Gallows", "Rat", "Broken", "Wolf", "Blood", "Cutthroat", "Viper", "Rusty", "Hang", "Thief", "Skull",
            "Mud", "Knife", "Vulture"},
        {" Den", " Hold", " Hollow", " Roost", " Keep", " Nest", " Pit", " Gate"},
        {}, {}, {}, {}, {}};
    switch (p_flavour) {
        case NameFlavour::COLD: return cold;
        case NameFlavour::DRY: return dry;
        case NameFlavour::TROPICAL: return tropical;
        case NameFlavour::STRONGHOLD: return stronghold;
        default: return temperate;
    }
}

const char* pick(const Words& p_words, double p_unit) {
    return p_words[static_cast<size_t>(p_unit * p_words.size())];
}

}

std::string settlement_name(uint32_t p_seed, int p_k, const NamePlace& p_place, std::unordered_set<std::string>& r_used) {
    const Parts& p = parts(p_place.flavour);
    // The most telling feature the place has, if this flavour has words for it.
    const Words* fitting = nullptr;
    const std::pair<bool, const Words*> features[] = {
        {p_place.mouth, &p.mouth}, {p_place.ford, &p.ford}, {p_place.coast, &p.coast}, {p_place.river, &p.river}, {p_place.hill, &p.hill}};
    for (const auto& [has, words] : features) {
        if (has && !words->empty()) {
            fitting = words;
            break;
        }
    }
    for (int t = 0;; t++) {
        const std::string first = pick(p.first, unit(p_seed, STREAM_SETTLEMENT, p_k, t, 1));
        const Words& ending = fitting && unit(p_seed, STREAM_SETTLEMENT, p_k, t, 2) < 0.55 ? *fitting : p.last;
        const std::string last = pick(ending, unit(p_seed, STREAM_SETTLEMENT, p_k, t, 3));
        const std::string name = first + (first.back() == last[0] && last.size() > 2 ? last.substr(1) : last);
        if (r_used.insert(name).second) return name;
        if (t > 60) {
            const std::string longer = (t % 2 ? "Upper " : "Lower ") + name;
            if (r_used.insert(longer).second) return longer;
        }
    }
}

}

#ifndef SPACETRAVELLER_OVERMAP_NAMES_H
#define SPACETRAVELLER_OVERMAP_NAMES_H

#include <cstdint>
#include <string>
#include <unordered_set>

// Settlement names, flavoured by climate and by what lies nearby: a town at a crossing tends to be a "-ford".
namespace overmap {

enum class NameFlavour : uint8_t {
    TEMPERATE,
    COLD,
    DRY,
    TROPICAL,
    STRONGHOLD,
};

struct NamePlace {
    NameFlavour flavour;
    bool ford, river, coast, mouth, hill;
};

// The k-th site's name, never one already in r_used.
std::string settlement_name(uint32_t p_seed, int p_k, const NamePlace& p_place, std::unordered_set<std::string>& r_used);

}

#endif

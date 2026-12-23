#ifndef SPACETRAVELLER_OVERMAP_WETLANDS_H
#define SPACETRAVELLER_OVERMAP_WETLANDS_H

#include <cstdint>

// Marshes, salt marshes and mudflats.
namespace overmap {

namespace MARSH {
constexpr double max_slope = 0.0015, max_hand = 0.0015, lake_rise = 0.002, noise = 0.9, scale = 30, threshold = 0.75;
}
namespace MUDFLATS {
constexpr double min_e = -0.004, max_e = 0.0005;
}
namespace SALT_MARSH {
constexpr double max_e = 0.005, max_slope = 0.002, noise = -0.05;
}
constexpr double MOUTH_REACH = 40; // chunks from a river mouth where salt marshes and mudflats form

enum class Wetland : uint8_t {
    NONE,
    MARSH,
    SALT_MARSH,
    MUDFLAT,
};

struct WetlandSite {
    double e, slope;
    bool coastal;
    double hand, flood, delta, mouth, lake_level;
};

Wetland wetland_at(uint32_t p_seed, double x, double y, const WetlandSite& s);

}

#endif

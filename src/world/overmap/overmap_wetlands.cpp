#include "world/overmap/overmap_wetlands.h"

#include "world/overmap/overmap_noise.h"

#include <limits>

namespace overmap {

Wetland wetland_at(uint32_t p_seed, double x, double y, const WetlandSite& s) {
    if ((s.mouth < MOUTH_REACH || s.delta > 0) && (s.coastal || s.e <= 0)) {
        if (s.e >= MUDFLATS::min_e && s.e <= MUDFLATS::max_e) return Wetland::MUDFLAT;
        if (s.delta == 0 && s.e > 0 && s.e <= SALT_MARSH::max_e && s.slope <= SALT_MARSH::max_slope &&
                fbm(p_seed, x, y, 20, 3, 102) > SALT_MARSH::noise) {
            return Wetland::SALT_MARSH;
        }
    }
    if (s.e <= 0 || s.slope > MARSH::max_slope) return Wetland::NONE;
    double wet = 0;
    if (s.flood > 0 && s.hand <= MARSH::max_hand) wet = s.flood;
    if (s.lake_level > -std::numeric_limits<double>::infinity() && s.e - s.lake_level < MARSH::lake_rise) {
        wet = std::max(wet, 1 - (s.e - s.lake_level) / MARSH::lake_rise);
    }
    wet = std::max(wet, s.delta);
    return wet > 0 && wet + MARSH::noise * fbm(p_seed, x, y, MARSH::scale, 3, 101) > MARSH::threshold ? Wetland::MARSH : Wetland::NONE;
}

}

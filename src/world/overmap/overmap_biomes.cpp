#include "world/overmap/overmap_biomes.h"

#include "world/overmap/overmap_noise.h"

namespace overmap {

double forest_density(uint32_t seed, double x, double y) {
    const double region = vnoise(seed, x, y, 22, STREAM_TERRAIN);
    const double edge = vnoise(seed, x, y, 5, STREAM_TERRAIN + 1);
    const double detail = vnoise(seed, x, y, 2.4, STREAM_TERRAIN + 2);
    return region + (edge - 0.5) * 0.34 + (detail - 0.5) * 0.10;
}

namespace {

namespace BIOME {
constexpr double treeline = TREELINE, rockline = 0, snowline = SNOWLINE, ragged = 1.2;
constexpr double tundra_below = 0.35, polar_ice = -9;
constexpr double tundra_snow = 0.85, tundra_snow_from = -3, tundra_rock = 0.07, tundra_bog = 0.3;
constexpr double tundra_bog_flat = 0.0015, tundra_bog_wet = 0.6;
constexpr double steep_rock = 0.015;
constexpr double desert = 0.12, dry = 0.4, aridity_jitter = 0.2, river_green = 0.55, warm = 13;
constexpr double dunes = 0.09, dunes_flat = 0.0015, dunes_share = 0.5;
constexpr double bog_max_temp = 10, bog_min_aridity = 1.2, bog_max_slope = 0.0012, bog_min_wetness = 0.8;
constexpr double bog_min_hand_m = 4, bog_share = 0.5;
constexpr double heath_cold = -6, heath_full = -2, heath_fade = 0.5, heath_warm = 3, heath_share = 0.42, heath_scale = 60;
constexpr double forest_threshold = 0.52, dry_threshold = 0.78, forest_from = 0.4, forest_full = 1;
constexpr double open_dry = 0.55;
constexpr double broadleaf = 8.5, conifer = 5, kind_noise = 1.5, pine_dry = 0.6;
constexpr double tropic = 20, jungle_wet = 0.85, jungle_threshold = 0.3, dry_forest_threshold = 0.5, thorn_scrub = 0.25;
}

constexpr double NOISE_SD = 0.286;

// Below `share` on about that share of the ground, in patches with broken edges.
double patch_share(uint32_t seed, double x, double y, double scale, int ch) {
    const double n = 0.75 * simplex2(seed, x / scale, y / scale, ch) +
        0.35 * simplex2(seed, x / (scale * 0.28), y / (scale * 0.28), ch + 1);
    return 1 / (1 + std::exp(-n * 4.2));
}

bool heath_at(uint32_t seed, double x, double y, double t) {
    if (t <= BIOME::heath_cold || t >= BIOME::heath_warm) return false;
    return patch_share(seed, x, y, BIOME::heath_scale, 136) <
        BIOME::heath_share * smooth_range(BIOME::heath_cold, BIOME::heath_full, t) *
        (1 - smooth_range(BIOME::heath_fade, BIOME::heath_warm, t));
}

Type tundra_at(uint32_t seed, double x, double y, const BiomeSite& s, double t) {
    if (patch_share(seed, x, y, 34, 130) < BIOME::tundra_snow * (1 - smooth_range(BIOME::polar_ice, BIOME::tundra_snow_from, t))) {
        return Type::SNOWFIELD;
    }
    if (patch_share(seed, x, y, 30, 132) < BIOME::tundra_rock) return Type::BARE_ROCK;
    if (s.slope < BIOME::tundra_bog_flat && s.wetness > BIOME::tundra_bog_wet && patch_share(seed, x, y, 22, 134) < BIOME::tundra_bog) {
        return Type::BOG;
    }
    if (heath_at(seed, x, y, t)) return Type::HEATH;
    return Type::TUNDRA;
}

}

Type biome_at(uint32_t seed, double x, double y, const BiomeSite& s) {
    // Altitude lines are temperatures with ragged edges, so they sit higher where it is warm.
    const double t = s.temp + BIOME::ragged * (0.6 * simplex2(seed, x / 7, y / 7, 81) + 0.8 * fbm(seed, x, y, 90, 2, 120));
    const bool low = s.e < BIOME::tundra_below * (1 + 0.15 * fbm(seed, x, y, 150, 2, 129) / NOISE_SD);
    if (t < (low ? BIOME::polar_ice : BIOME::snowline)) return Type::SNOWFIELD;
    if (!low && t < BIOME::rockline) return Type::BARE_ROCK;
    if (s.steep * (1 + 0.25 * simplex2(seed, x / 5, y / 5, 121)) > BIOME::steep_rock) return Type::BARE_ROCK;
    if (t < BIOME::treeline) return low ? tundra_at(seed, x, y, s, t) : Type::BARE_ROCK;
    const bool tropical = t > BIOME::tropic;

    auto patch = [&](double scale, int ch) { return vnoise(seed, x, y, scale, ch); };
    double ai = s.aridity * std::exp(BIOME::aridity_jitter * fbm(seed, x, y, 60, 3, 127) / 0.25);
    if (s.wetness >= BIOME::river_green) ai = std::max(ai, BIOME::dry);
    if (ai < BIOME::desert) {
        if (ai < BIOME::dunes && s.slope < BIOME::dunes_flat && patch(40, 123) < BIOME::dunes_share) return Type::DUNES;
        return Type::DESERT;
    }
    if (ai < BIOME::dry) {
        if (tropical) return patch(12, 124) < BIOME::thorn_scrub ? Type::SCRUB : Type::SAVANNA;
        return s.temp > BIOME::warm && patch(12, 124) < 0.6 ? Type::SCRUB : Type::DRY_GRASSLAND;
    }
    if (s.temp < BIOME::bog_max_temp && ai > BIOME::bog_min_aridity && s.slope < BIOME::bog_max_slope &&
            s.wetness > BIOME::bog_min_wetness && s.hand * METERS_PER_UNIT > BIOME::bog_min_hand_m &&
            patch(18, 125) < BIOME::bog_share) {
        return Type::BOG;
    }
    if (heath_at(seed, x, y, t)) return Type::HEATH;

    const bool jungle = tropical && ai >= BIOME::jungle_wet;
    const double threshold = jungle ? BIOME::jungle_threshold
        : tropical ? BIOME::dry_forest_threshold
        : BIOME::forest_threshold + (BIOME::dry_threshold - BIOME::forest_threshold) *
            (1 - smooth_range(BIOME::forest_from, BIOME::forest_full, ai));
    if (forest_density(seed, x, y) <= threshold) {
        if (jungle) return Type::BAMBOO_FOREST;
        if (tropical) return Type::SAVANNA;
        return ai < BIOME::open_dry ? Type::DRY_GRASSLAND : Type::PLAINS;
    }
    if (tropical) return jungle ? Type::JUNGLE : Type::DRY_FOREST;
    const double k = s.temp + BIOME::kind_noise * fbm(seed, x, y, 300, 2, 122) / NOISE_SD;
    if (k < BIOME::conifer || (ai < BIOME::pine_dry && s.temp < BIOME::warm)) return Type::CONIFER_FOREST;
    return k < BIOME::broadleaf ? Type::MIXED_FOREST : Type::FOREST;
}

}

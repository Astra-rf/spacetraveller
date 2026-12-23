#ifndef SPACETRAVELLER_OVERMAP_NOISE_H
#define SPACETRAVELLER_OVERMAP_NOISE_H

#include <algorithm>
#include <cmath>
#include <cstdint>

// Seeded hashing and noise. Every value is a pure function of the seed and its inputs.
namespace overmap {

constexpr double TAU = 6.283185307179586;
constexpr int REGION = 256;
constexpr double CENTER_X = 127.0;
constexpr double CENTER_Y = 128.0;
constexpr double METERS_PER_UNIT = 2000.0;

enum Stream : uint32_t {
    STREAM_CITY = 1,
    STREAM_LOT = 2,
    STREAM_TERRAIN = 3,
    STREAM_FEATURE = 4,
    STREAM_ZONE = 5,
    STREAM_CLIMATE = 7,
    STREAM_FARM = 8,
    STREAM_SETTLEMENT = 9,
};

inline uint32_t mix(uint32_t h) {
    h = (h ^ (h >> 16)) * 0x85ebca6bu;
    h = (h ^ (h >> 13)) * 0xc2b2ae35u;
    return h ^ (h >> 16);
}

template <typename... Values>
inline uint32_t hash(Values... values) {
    uint32_t h = 0;
    ((h = mix((h + 0x9e3779b9u) ^ static_cast<uint32_t>(values))), ...);
    return h;
}

template <typename... Values>
inline double unit(Values... values) {
    return hash(values...) / 4294967296.0;
}

inline double smooth_range(double a, double b, double v) {
    const double t = std::clamp((v - a) / (b - a), 0.0, 1.0);
    return t * t * (3 - 2 * t);
}

inline int round_int(double v) {
    return static_cast<int>(std::lround(v));
}

// A stream of numbers in [0, 1) that goes on where it left off.
struct Sequence {
    uint32_t seed;
    uint32_t i = 0;

    double operator()() { return unit(seed, STREAM_CITY, i++); }
};

double vnoise(uint32_t seed, double x, double y, double scale, int ch);
double simplex2(uint32_t seed, double x, double y, int ch);
double fbm(uint32_t seed, double x, double y, double scale, int octaves, int ch, double gain = 0.5);
double ridged(uint32_t seed, double x, double y, double scale, int octaves, int ch);

}

#endif

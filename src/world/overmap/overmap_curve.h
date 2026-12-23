#ifndef SPACETRAVELLER_OVERMAP_CURVE_H
#define SPACETRAVELLER_OVERMAP_CURVE_H

#include <array>
#include <cstddef>
#include <cmath>
#include <cstdint>
#include <vector>

// A river's line, one point every half chunk.
namespace overmap {

constexpr double CHUNK_M = 24;
constexpr uint32_t STREAM_RIVER = 6;

namespace RIVER {
constexpr double min_km2 = 4, width_per_sqrt_km2 = 1.0, river_width = 12;
constexpr double wander = 0.45, wander_scale = 60;
constexpr double meander_wave = 11, meander_amp = 2.5, min_wave = 12, min_amp = 1;
constexpr double flat_slope = 0.0003, steep_slope = 0.0015;
constexpr double step = 0.5;
constexpr int bucket = 32;
constexpr double valley_reach = 18, bank_slope = 0.004, wall_from = 6, wall_slope = 0.01, wall_fade = 4;
constexpr double near_pad = 4;
constexpr int far_stride = 4;
constexpr double min_bed = 0.001;
}

namespace FLOODPLAIN {
constexpr double base = 1, per_width = 8, rise = 0.0001;
}

// What a river point is besides plain water; higher codes win where points share a chunk.
enum RiverFeature : uint8_t {
    FEATURE_NONE,
    FEATURE_ESTUARY,
    FEATURE_RAPIDS,
    FEATURE_SPRING,
    FEATURE_FORD,
    FEATURE_WATERFALL,
};

inline double river_width_m(double p_km2) {
    return RIVER::width_per_sqrt_km2 * std::sqrt(p_km2);
}

// Chunks of flat ground each side of a channel; none on steep beds.
inline double floodplain_width(double p_width_m, double p_flat) {
    return (FLOODPLAIN::base + FLOODPLAIN::per_width * p_width_m / CHUNK_M) * p_flat;
}

// x, y, catchment km², coarse bed, Strahler order, meander swing size, sin of the meander phase.
using CurvePoint = std::array<double, 7>;

struct Curve {
    std::vector<double> x, y, km2, coarse_bed, order, amp, swing;
    std::vector<double> width, bed, flat, fall_m;
    std::vector<uint8_t> feat;
    std::vector<double> raw_ground, grad1, grad8;

    int size() const { return static_cast<int>(x.size()); }
};

// Corner cutting that keeps both ends, so a line still ends where it should.
template <size_t N>
std::vector<std::array<double, N>> chaikin(const std::vector<std::array<double, N>>& p_points) {
    const size_t n = p_points.size();
    if (n < 3) return p_points;
    std::vector<std::array<double, N>> out{p_points[0]};
    for (size_t k = 0; k + 1 < n; k++) {
        const std::array<double, N>& a = p_points[k];
        const std::array<double, N>& b = p_points[k + 1];
        std::array<double, N> p;
        if (k > 0) {
            for (size_t j = 0; j < N; j++) p[j] = 0.75 * a[j] + 0.25 * b[j];
            out.push_back(p);
        }
        if (k + 2 < n) {
            for (size_t j = 0; j < N; j++) p[j] = 0.25 * a[j] + 0.75 * b[j];
            out.push_back(p);
        }
    }
    out.push_back(p_points[n - 1]);
    return out;
}

// Points every RIVER::step chunks along the line, plus its exact end. Every value is interpolated.
template <size_t N>
std::vector<std::array<double, N>> resample(const std::vector<std::array<double, N>>& p_points) {
    std::vector<std::array<double, N>> out{p_points[0]};
    double carry = 0;
    for (size_t k = 0; k + 1 < p_points.size(); k++) {
        const std::array<double, N>& a = p_points[k];
        const std::array<double, N>& b = p_points[k + 1];
        const double len = std::hypot(b[0] - a[0], b[1] - a[1]);
        double s = RIVER::step - carry;
        for (; s < len; s += RIVER::step) {
            const double t = s / len;
            std::array<double, N> p;
            for (size_t j = 0; j < N; j++) p[j] = a[j] + (b[j] - a[j]) * t;
            out.push_back(p);
        }
        carry = len - (s - RIVER::step);
    }
    const std::array<double, N>& end = p_points.back();
    const std::array<double, N>& prev = out.back();
    if (std::hypot(end[0] - prev[0], end[1] - prev[1]) > 1e-6) out.push_back(end);
    return out;
}

// Smooths the control points, gives them meanders and resamples them every RIVER::step chunks.
Curve build_curve(const std::vector<CurvePoint>& p_points, uint32_t p_seed, int p_id);

}

#endif

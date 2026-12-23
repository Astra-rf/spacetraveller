#include "world/overmap/overmap_noise.h"

#include <array>

namespace overmap {

namespace {

const double SIMPLEX_F2 = (std::sqrt(3.0) - 1) / 2;
const double SIMPLEX_G2 = (3 - std::sqrt(3.0)) / 6;

struct Gradients {
    std::array<double, 16> x;
    std::array<double, 16> y;
    Gradients() {
        for (int i = 0; i < 16; i++) {
            x[i] = std::cos(i * 3.141592653589793 / 8);
            y[i] = std::sin(i * 3.141592653589793 / 8);
        }
    }
};
const Gradients GRAD;

uint32_t wrap_mul(double a, uint32_t b) {
    return static_cast<uint32_t>(static_cast<int64_t>(a)) * b;
}

double simplex_corner(uint32_t base, double dx, double dy, double i, double j) {
    double f = 0.5 - dx * dx - dy * dy;
    if (f <= 0) return 0;
    const uint32_t g = mix(mix(base ^ wrap_mul(i, 0x85ebca6bu)) + wrap_mul(j, 0xc2b2ae35u)) & 15;
    f *= f;
    return f * f * (GRAD.x[g] * dx + GRAD.y[g] * dy);
}

double smooth(double t) {
    return t * t * (3 - 2 * t);
}

}

double vnoise(uint32_t seed, double x, double y, double scale, int ch) {
    const double gx = x / scale, gy = y / scale;
    const double x0 = std::floor(gx), y0 = std::floor(gy);
    const double fx = smooth(gx - x0), fy = smooth(gy - y0);
    const int ix = static_cast<int>(x0), iy = static_cast<int>(y0);
    auto v = [&](int px, int py) { return unit(seed, px, py, ch); };
    const double a = v(ix, iy) * (1 - fx) + v(ix + 1, iy) * fx;
    const double b = v(ix, iy + 1) * (1 - fx) + v(ix + 1, iy + 1) * fx;
    return a * (1 - fy) + b * fy;
}

double simplex2(uint32_t seed, double x, double y, int ch) {
    const double s = (x + y) * SIMPLEX_F2;
    const double i = std::floor(x + s), j = std::floor(y + s), t = (i + j) * SIMPLEX_G2;
    const double x0 = x - (i - t), y0 = y - (j - t);
    const int i1 = x0 > y0 ? 1 : 0, j1 = 1 - i1;
    const double x1 = x0 - i1 + SIMPLEX_G2, y1 = y0 - j1 + SIMPLEX_G2;
    const double x2 = x0 - 1 + 2 * SIMPLEX_G2, y2 = y0 - 1 + 2 * SIMPLEX_G2;
    const uint32_t base = mix(seed + static_cast<uint32_t>(ch) * 0x9e3779b1u);
    return 70 * (simplex_corner(base, x0, y0, i, j) + simplex_corner(base, x1, y1, i + i1, j + j1) +
        simplex_corner(base, x2, y2, i + 1, j + 1));
}

double fbm(uint32_t seed, double x, double y, double scale, int octaves, int ch, double gain) {
    double sum = 0, amp = 1, norm = 0, f = 1 / scale;
    for (int o = 0; o < octaves; o++) {
        sum += amp * simplex2(seed, x * f, y * f, ch * 31 + o);
        norm += amp;
        amp *= gain;
        f *= 2.03;
    }
    return sum / norm;
}

double ridged(uint32_t seed, double x, double y, double scale, int octaves, int ch) {
    double sum = 0, amp = 1, norm = 0, f = 1 / scale, weight = 1;
    for (int o = 0; o < octaves; o++) {
        double n = 1 - std::abs(simplex2(seed, x * f, y * f, ch * 31 + o));
        n *= n * weight;
        weight = std::min(1.0, n * 2);
        sum += n * amp;
        norm += amp;
        amp *= 0.5;
        f *= 2.03;
    }
    return sum / norm;
}

}

#include "world/overmap/overmap_curve.h"

#include "world/overmap/overmap_noise.h"

namespace overmap {

namespace {

// Swings an evenly spaced line from side to side. Wave and swing grow with channel width and
// fade out on steep beds and at both ends.
std::vector<CurvePoint> meander(const std::vector<CurvePoint>& p_points, uint32_t p_seed, int p_id) {
    const int n = static_cast<int>(p_points.size()), span = 16;
    const double total = (n - 1) * RIVER::step;
    double phase = TAU * unit(p_seed, STREAM_RIVER, p_id, 1), s = 0;
    std::vector<CurvePoint> out(n);
    for (int k = 0; k < n; k++) {
        const CurvePoint& p = p_points[k];
        const CurvePoint& a = p_points[std::max(0, k - 1)];
        const CurvePoint& b = p_points[std::min(n - 1, k + 1)];
        double tx = b[0] - a[0], ty = b[1] - a[1];
        double tl = std::hypot(tx, ty);
        if (tl == 0) tl = 1;
        tx /= tl;
        ty /= tl;
        const double w = river_width_m(p[2]) / CHUNK_M;
        const double wave = std::max(RIVER::min_wave, RIVER::meander_wave * w);
        const int up = std::max(0, k - span), down = std::min(n - 1, k + span);
        const double gradient = (p_points[up][3] - p_points[down][3]) / (std::max(1, down - up) * RIVER::step);
        const double flat = 1 - smooth_range(RIVER::flat_slope, RIVER::steep_slope, gradient);
        const double taper = smooth_range(0, wave, s) * smooth_range(0, wave, total - s);
        const double vary = simplex2(p_seed, s / 40, p_id * 7.31, 98);
        const double amp = std::max(RIVER::min_amp, RIVER::meander_amp * w) * flat * taper * (0.8 + 0.2 * vary);
        const double swing = std::sin(phase);
        phase += RIVER::step * TAU / wave * (1 + 0.35 * vary);
        s += RIVER::step;
        out[k] = {p[0] - ty * amp * swing, p[1] + tx * amp * swing, p[2], p[3], p[4], amp, swing};
    }
    return out;
}

}

Curve build_curve(const std::vector<CurvePoint>& p_points, uint32_t p_seed, int p_id) {
    const std::vector<CurvePoint> base = resample(chaikin(chaikin(chaikin(p_points))));
    const std::vector<CurvePoint> points = resample(meander(base, p_seed, p_id));
    Curve c;
    for (const CurvePoint& p : points) {
        c.x.push_back(p[0]);
        c.y.push_back(p[1]);
        c.km2.push_back(p[2]);
        c.coarse_bed.push_back(p[3]);
        c.order.push_back(p[4]);
        c.amp.push_back(p[5]);
        c.swing.push_back(p[6]);
        c.width.push_back(river_width_m(p[2]));
    }
    const size_t n = points.size();
    c.bed = c.coarse_bed;
    c.flat.assign(n, 1);
    c.feat.assign(n, FEATURE_NONE);
    c.fall_m.assign(n, 0);
    return c;
}

}

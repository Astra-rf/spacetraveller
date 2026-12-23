#include "world/overmap/overmap_climate.h"

#include "world/overmap/overmap_noise.h"
#include "world/overmap/overmap_terrain.h"

#include <limits>

namespace overmap {

namespace {

namespace CLIMATE {
constexpr double mid_temp = 12;
constexpr double cold_at[] = {0.01, 0.12}, cold_temp[] = {-5, 4};
constexpr double hot_at[] = {0.71, 0.97}, hot_temp[] = {23.5, 29};
constexpr double mid_margin = 0.7;
constexpr double humidity_dry = 1.5, humidity_dry_hot = 5, humidity_wet = 0.4, humidity_wet_hot = 0.8;
constexpr double hot_dry = 0.15, dry_from = 13, hot_from = 22;
constexpr double wobble = 260, wobble_scale = 1800;
constexpr double lapse = 6.5, sunny_slope = 2.5;
constexpr double rain_ref = 1100, recharge_km = 20, inland_loss_per_km = 0.0004, lift_loss_per_m = 0.0003;
constexpr double lift_relax_per_km = 3, recycle = 0.5, recycle_km = 200, drift_km = 6;
constexpr double upslope = 0.015, leeside = 0.008, lee_min = 0.5;
constexpr int smooth_cells = 6;
constexpr double variation = 0.1, wind_swing = 0.3;
constexpr double runoff_ref = 550, budyko_w = 2.6, runoff_knee = 1, runoff_max = 1.5;
}

constexpr double CHUNK_KM = 0.024;
constexpr double NOISE_SD = 0.286;
constexpr double PLATE_REACH = 5120 + 600;

std::vector<double> along(const std::vector<std::pair<double, double>>& points, double ux, double uy) {
    std::vector<double> sorted;
    sorted.reserve(points.size());
    for (const auto& p : points) sorted.push_back(p.first * ux + p.second * uy);
    std::sort(sorted.begin(), sorted.end());
    return sorted;
}

double at(const std::vector<double>& sorted, double share) {
    if (sorted.empty()) return std::numeric_limits<double>::quiet_NaN();
    const size_t i = static_cast<size_t>(std::floor(share * sorted.size()));
    return sorted[std::min(sorted.size() - 1, i)];
}

double runoff_mm(double p, double pet) {
    if (p <= 0) return 0;
    const double phi = pet / p, w = CLIMATE::budyko_w;
    return std::max(0.0, p * (std::pow(1 + std::pow(phi, w), 1 / w) - phi));
}

}

PlateClimate::PlateClimate(const Terrain& p_terrain) : seed(p_terrain.seed()) {
    std::vector<std::pair<double, double>> land;
    for (double y = -PLATE_REACH; y <= PLATE_REACH; y += 96) {
        for (double x = -PLATE_REACH; x <= PLATE_REACH; x += 96) {
            if (p_terrain.edge_at(CENTER_X + x, CENTER_Y + y) > 0 && p_terrain.elevation_at(CENTER_X + x, CENTER_Y + y) > 0) {
                land.push_back({x, y});
            }
        }
    }

    // The hot direction is one that leaves the middle enough land on both sides of the temperate band.
    struct Option {
        double ux, uy, margin;
        std::vector<double> sorted;
    };
    const double cold_share = CLIMATE::cold_at[1], hot_share = CLIMATE::hot_at[0];
    const double turn = unit(seed, STREAM_CLIMATE, 1);
    std::vector<Option> options;
    for (int k = 0; k < 24; k++) {
        const double a = TAU * (k + turn) / 24;
        Option option{std::cos(a), std::sin(a), 0, along(land, std::cos(a), std::sin(a))};
        option.margin = std::min(-at(option.sorted, cold_share), at(option.sorted, hot_share));
        options.push_back(std::move(option));
    }
    double best = -std::numeric_limits<double>::infinity();
    for (const Option& option : options) best = std::max(best, option.margin);
    std::vector<const Option*> good;
    for (const Option& option : options) {
        if (option.margin >= best * CLIMATE::mid_margin) good.push_back(&option);
    }
    const Option& chosen = good.empty()
        ? options[0]
        : *good[static_cast<size_t>(std::floor(unit(seed, STREAM_CLIMATE, 2) * good.size()))];
    ux = chosen.ux;
    uy = chosen.uy;
    const std::vector<double>& s = chosen.sorted;

    for (int i = 0; i < 2; i++) knots.push_back({at(s, CLIMATE::cold_at[i]), CLIMATE::cold_temp[i]});
    knots.push_back({0, CLIMATE::mid_temp});
    for (int i = 0; i < 2; i++) knots.push_back({at(s, CLIMATE::hot_at[i]), CLIMATE::hot_temp[i]});
    for (size_t i = 1; i < knots.size(); i++) knots[i].first = std::max(knots[i].first, knots[i - 1].first + 1);

    // The wind blows across the hot axis, from the wet side to the dry one.
    const double side = unit(seed, STREAM_CLIMATE, 3) < 0.5 ? -1 : 1;
    wx = -uy * side;
    wy = ux * side;
    const double hot_line = at(s, hot_share);
    const std::vector<double> all_sorted = along(land, wx, wy);
    std::vector<std::pair<double, double>> hot_land;
    for (const auto& p : land) {
        if (p.first * ux + p.second * uy > hot_line) hot_land.push_back(p);
    }
    const std::vector<double> hot_sorted = along(hot_land, wx, wy);
    auto reach = [](const std::vector<double>& sorted, double mid) {
        return Reach{mid, std::max(200.0, mid - at(sorted, 0.08)), std::max(200.0, at(sorted, 0.92) - mid)};
    };
    hot_from = std::max(1.0, hot_line);
    all = reach(all_sorted, 0);
    hot = reach(hot_sorted, at(hot_sorted, 0.5));
    const double swing = CLIMATE::wind_swing * (2 * unit(seed, STREAM_CLIMATE, 4) - 1);
    wind_x = wx * std::cos(swing) - wy * std::sin(swing);
    wind_y = wx * std::sin(swing) + wy * std::cos(swing);
    for (int k = 0; k < 2; k++) bend[k] = fbm(seed, CENTER_X, CENTER_Y, CLIMATE::wobble_scale, 2, 110 + k);
}

double PlateClimate::axis(double x, double y, double ax, double ay, int k) const {
    return (x - CENTER_X) * ax + (y - CENTER_Y) * ay +
        CLIMATE::wobble / NOISE_SD * (fbm(seed, x, y, CLIMATE::wobble_scale, 2, 110 + k) - bend[k]);
}

double PlateClimate::regional_temp(double x, double y) const {
    const double u = axis(x, y, ux, uy, 0);
    if (u <= knots[0].first) return knots[0].second;
    for (size_t i = 1; i < knots.size(); i++) {
        if (u < knots[i].first) {
            const auto [a, ta] = knots[i - 1];
            const auto [b, tb] = knots[i];
            return ta + (tb - ta) * (u - a) / (b - a);
        }
    }
    return knots.back().second;
}

double PlateClimate::regional_humidity(double x, double y, double temp) const {
    const double u = (x - CENTER_X) * ux + (y - CENTER_Y) * uy, v = axis(x, y, wx, wy, 1);
    const double t = smooth_range(0, hot_from, u), mid = hot.mid * t;
    const double up = all.up + (hot.up - all.up) * t, down = all.down + (hot.down - all.down) * t;
    const double m = std::clamp(v < mid ? (mid - v) / up : (mid - v) / down, -1.2, 1.2);
    const double heat = smooth_range(CLIMATE::dry_from, CLIMATE::hot_from, temp);
    auto blend = [heat](double a, double b) { return a + (b - a) * heat; };
    const double spread = m < 0 ? blend(CLIMATE::humidity_dry, CLIMATE::humidity_dry_hot)
                                : blend(CLIMATE::humidity_wet, CLIMATE::humidity_wet_hot);
    return std::exp(spread * m - CLIMATE::hot_dry * heat);
}

double PlateClimate::temperature_at(double x, double y, double e, double south_fall) const {
    double t = regional_temp(x, y) - CLIMATE::lapse * std::max(0.0, e) * METERS_PER_UNIT / 1000;
    t += CLIMATE::sunny_slope * std::clamp(south_fall * 2, -1.0, 1.0);
    return t;
}

GridClimate PlateClimate::grid_climate(int x0, int y0, int w, int h, int cell, const std::vector<uint8_t>& land,
        const std::vector<float>& base) const {
    const int n = w * h;
    auto cell_x = [&](int i) { return x0 + (i % w) * cell + cell / 2.0; };
    auto cell_y = [&](int i) { return y0 + (i / w) * cell + cell / 2.0; };
    GridClimate result;
    result.temp.assign(n, 0);
    result.precip.assign(n, 0);
    result.runoff.assign(n, 0);
    std::vector<float> humid(n), ground(n);
    for (int i = 0; i < n; i++) {
        const double t0 = regional_temp(cell_x(i), cell_y(i));
        humid[i] = static_cast<float>(regional_humidity(cell_x(i), cell_y(i), t0));
        const double height = land[i] ? std::max(0.0, static_cast<double>(base[i])) : 0.0;
        result.temp[i] = static_cast<float>(t0 - CLIMATE::lapse * height * METERS_PER_UNIT / 1000);
        ground[i] = static_cast<float>(height * METERS_PER_UNIT);
    }
    // Slopes are read at the scale of hills and ranges, not single cells.
    for (int k = 0; k < 2; k++) box_blur(ground, w, h, CLIMATE::smooth_cells);

    // March downwind one cell at a time; each cell takes its air from one step upwind.
    const bool along_x = std::abs(wind_x) >= std::abs(wind_y);
    const int A = along_x ? w : h, B = along_x ? h : w;
    const double ua = along_x ? wind_x : wind_y, ub = along_x ? wind_y : wind_x;
    const int dir = ua >= 0 ? 1 : -1;
    const double shift = ub / std::abs(ua), step_km = cell * CHUNK_KM / std::abs(ua);
    auto idx = [&](int a, int b) { return along_x ? b * w + a : a * w + b; };
    std::vector<float> q(B), q_next(B), g_prev(B), g_next(B), top(B), top_next(B);
    const double recharge = 1 - std::exp(-step_km / CLIMATE::recharge_km);
    const double recycle = 1 - std::exp(-step_km / CLIMATE::recycle_km);
    const double drift = 1 - std::exp(-step_km / CLIMATE::drift_km);
    for (int s = 0; s < A; s++) {
        const int a = dir > 0 ? s : A - 1 - s;
        for (int b = 0; b < B; b++) {
            const int i = idx(a, b);
            const double air = CLIMATE::rain_ref * humid[i];
            double q_up, g_up, top_up;
            if (s == 0) {
                q_up = air;
                g_up = ground[i];
                top_up = 0;
            } else {
                const double bb = std::max(0.0, std::min(static_cast<double>(B - 1), b - shift));
                const int b0 = std::min(B - 2, static_cast<int>(std::floor(bb)));
                const double t = bb - b0;
                q_up = q[b0] * (1 - t) + q[b0 + 1] * t;
                g_up = g_prev[b0] * (1 - t) + g_prev[b0 + 1] * t;
                top_up = top[b0] * (1 - t) + top[b0 + 1] * t;
            }
            top_up = std::max(0.0, top_up - CLIMATE::lift_relax_per_km * step_km);
            if (!land[i]) {
                const double qi = q_up + (air - q_up) * recharge;
                q_next[b] = static_cast<float>(qi);
                result.precip[i] = static_cast<float>(qi);
                top_next[b] = static_cast<float>(top_up);
            } else {
                const double rise = (ground[i] - g_up) / step_km;
                const double factor = rise >= 0 ? 1 + CLIMATE::upslope * rise
                                                : std::max(CLIMATE::lee_min, 1 + CLIMATE::leeside * rise);
                result.precip[i] = static_cast<float>(q_up * factor);
                const double new_lift = std::max(0.0, ground[i] - top_up);
                double qi = q_up * std::exp(-step_km * CLIMATE::inland_loss_per_km - new_lift * CLIMATE::lift_loss_per_m);
                const double back = CLIMATE::recycle * air;
                if (qi < back) {
                    qi += (back - qi) * recycle;
                } else if (qi > air) {
                    qi += (air - qi) * drift;
                }
                q_next[b] = static_cast<float>(qi);
                top_next[b] = static_cast<float>(std::max(top_up, static_cast<double>(ground[i])));
            }
            g_next[b] = ground[i];
        }
        std::swap(q, q_next);
        std::swap(g_prev, g_next);
        std::swap(top, top_next);
    }

    box_blur(result.precip, w, h, 1);
    for (int i = 0; i < n; i++) {
        result.precip[i] = static_cast<float>(result.precip[i] *
            (1 + 2 * CLIMATE::variation * fbm(seed, cell_x(i), cell_y(i), 2000, 2, 95)));
    }
    for (int i = 0; i < n; i++) {
        if (!land[i]) continue;
        const double u = runoff_mm(result.precip[i], potential_evaporation(result.temp[i])) / CLIMATE::runoff_ref;
        const double knee = CLIMATE::runoff_knee, span = CLIMATE::runoff_max - CLIMATE::runoff_knee;
        result.runoff[i] = static_cast<float>(u <= knee ? u : knee + span * std::tanh((u - knee) / span));
    }
    return result;
}

double potential_evaporation(double temp) {
    return std::max(150.0, 250 + 45 * temp);
}

double ground_wetness(double aridity, double flow_km2, double slope, double hand) {
    const double climate = smooth_range(0.05, 1.2, aridity);
    const double upslope_m = std::max(flow_km2, 0.02) * 1e6 / (16 * 24);
    const double tan_slope = std::max(slope * METERS_PER_UNIT / 24, 0.002);
    const double lie = smooth_range(7, 14, std::log(upslope_m / tan_slope));
    const double riverside = 1 - smooth_range(0.5, 6, hand * METERS_PER_UNIT);
    return std::max(climate * (0.5 + 0.5 * lie), riverside * (0.55 + 0.45 * climate));
}

void box_blur(std::vector<float>& a, int w, int h, int r) {
    if (r <= 0) return;
    std::vector<float> tmp(a.size());
    const int k = 2 * r + 1;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            double s = 0;
            for (int d = -r; d <= r; d++) s += a[y * w + std::clamp(x + d, 0, w - 1)];
            tmp[y * w + x] = static_cast<float>(s / k);
        }
    }
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            double s = 0;
            for (int d = -r; d <= r; d++) s += tmp[std::clamp(y + d, 0, h - 1) * w + x];
            a[y * w + x] = static_cast<float>(s / k);
        }
    }
}

}

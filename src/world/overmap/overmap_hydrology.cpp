#include "world/overmap/overmap_hydrology.h"

#include "world/overmap/overmap_biomes.h"
#include "world/overmap/overmap_heap.h"
#include "world/overmap/overmap_noise.h"
#include "world/overmap/overmap_terrain.h"

#include <array>
#include <limits>

namespace overmap {

namespace {

namespace HYDRO {
constexpr int rim = 24;
constexpr double eps = 1e-5, lake_min_depth = 0.004, breach_depth = 0.02;
constexpr int erosion_iterations = 12;
constexpr double erosion_k = 0.375, erosion_m = 0.5, channel_km2 = 2, diffusion = 0.05;
}

std::array<double, 4> bspline(double t) {
    const double u = 1 - t;
    return {u * u * u / 6, (3 * t * t * t - 6 * t * t + 4) / 6, (-3 * t * t * t + 3 * t * t + 3 * t + 1) / 6, t * t * t / 6};
}

}

template <typename Fn>
void Hydrology::neighbours(int i, Fn fn) const {
    const int n = w * h, x = i % w;
    const int offsets[8] = {-1, 1, -w, w, -w - 1, -w + 1, w - 1, w + 1};
    for (int d : offsets) {
        const int j = i + d;
        if (j < 0 || j >= n || std::abs(j % w - x) > 1) continue;
        fn(j);
    }
}

Hydrology::Hydrology(const Terrain& p_terrain, const PlateClimate& p_climate) {
    // Flood out from the middle through every coarse cell inside the plate.
    const double reach = 5120 + 600;
    const int sx0 = static_cast<int>(std::floor((CENTER_X - reach) / CELL)) * CELL;
    const int sy0 = static_cast<int>(std::floor((CENTER_Y - reach) / CELL)) * CELL;
    const int sw = static_cast<int>(std::ceil(2 * reach / CELL)) + 1;
    std::vector<uint8_t> state(static_cast<size_t>(sw) * sw, 0);
    std::vector<int> member;
    auto test = [&](int i) {
        if (state[i]) return;
        const double edge = p_terrain.edge_at(sx0 + (i % sw) * CELL + CELL / 2.0, sy0 + (i / sw) * CELL + CELL / 2.0);
        state[i] = edge >= 0 ? 1 : 2;
        if (state[i] == 1) member.push_back(i);
    };
    test(static_cast<int>(std::floor((CENTER_Y - sy0) / CELL)) * sw + static_cast<int>(std::floor((CENTER_X - sx0) / CELL)));
    for (size_t q = 0; q < member.size(); q++) {
        const int i = member[q], x = i % sw, y = i / sw;
        if (x == 0 || y == 0 || x == sw - 1 || y == sw - 1) continue;
        test(i - 1);
        test(i + 1);
        test(i - sw);
        test(i + sw);
    }

    int mx0 = sw, my0 = sw, mx1 = 0, my1 = 0;
    for (int i : member) {
        mx0 = std::min(mx0, i % sw);
        my0 = std::min(my0, i / sw);
        mx1 = std::max(mx1, i % sw);
        my1 = std::max(my1, i / sw);
    }
    w = mx1 - mx0 + 1 + 2 * HYDRO::rim;
    h = my1 - my0 + 1 + 2 * HYDRO::rim;
    x0 = sx0 + (mx0 - HYDRO::rim) * CELL;
    y0 = sy0 + (my0 - HYDRO::rim) * CELL;
    const int n = w * h;

    in_zone.assign(n, 0);
    for (int m : member) in_zone[(m / sw - my0 + HYDRO::rim) * w + m % sw - mx0 + HYDRO::rim] = 1;
    elev.resize(n);
    for (int i = 0; i < n; i++) {
        elev[i] = static_cast<float>(p_terrain.elevation_at(cell_x(i), cell_y(i)));
    }

    // Sea: flood from outside the plate through cells at or below sea level.
    base = elev;
    sea.assign(n, 0);
    std::vector<int> queue;
    for (int i = 0; i < n; i++) {
        if (!in_zone[i]) {
            sea[i] = 1;
            queue.push_back(i);
        }
    }
    for (size_t q = 0; q < queue.size(); q++) {
        neighbours(queue[q], [&](int j) {
            if (!sea[j] && elev[j] <= 0) {
                sea[j] = 1;
                queue.push_back(j);
            }
        });
    }

    std::vector<uint8_t> land(n);
    for (int i = 0; i < n; i++) land[i] = in_zone[i] && !sea[i];
    climate = p_climate.grid_climate(x0, y0, w, h, CELL, land, base);
    std::vector<float> rain(n, 0);
    for (int i = 0; i < n; i++) {
        if (land[i]) rain[i] = climate.runoff[i];
    }

    filled.assign(n, 0);
    parent.assign(n, -1);
    order.assign(n, 0);
    acc.assign(n, 0);
    erode(elev, rain);
    erosion.resize(n);
    for (int i = 0; i < n; i++) erosion[i] = static_cast<float>(static_cast<double>(elev[i]) - base[i]);
    route(elev);
    accumulate(rain);

    // Lakes: hollows still holding water once their outlet is cut down by the breach depth.
    auto wet = [&](int i) {
        return !sea[i] && in_zone[i] && static_cast<double>(filled[i]) - HYDRO::breach_depth - elev[i] >= HYDRO::lake_min_depth;
    };
    lake_id.assign(n, -1);
    for (int k = 0; k < count; k++) {
        const int start = order[k];
        if (lake_id[start] >= 0 || !wet(start)) continue;
        const int id = static_cast<int>(lake_levels.size());
        std::vector<int> cells{start};
        lake_id[start] = id;
        for (size_t q = 0; q < cells.size(); q++) {
            neighbours(cells[q], [&](int j) {
                if (lake_id[j] < 0 && wet(j)) {
                    lake_id[j] = id;
                    cells.push_back(j);
                }
            });
        }
        double level = -std::numeric_limits<double>::infinity();
        for (int c : cells) level = std::max(level, filled[c] - HYDRO::breach_depth);
        lake_levels.push_back(level);
    }
}

// Priority flood inland from the coast (Barnes et al. 2014): each land cell drains to its
// lowest already-reached neighbour, and hollows fill to their spill level.
void Hydrology::route(const std::vector<float>& z) {
    const int n = w * h;
    std::fill(parent.begin(), parent.end(), -1);
    std::vector<uint8_t> done(n, 0);
    count = 0;
    MinHeap<int> heap;
    for (int i = 0; i < n; i++) {
        if (sea[i]) done[i] = 1;
    }
    for (int i = 0; i < n; i++) {
        if (!sea[i]) continue;
        bool coast = false;
        neighbours(i, [&](int j) { coast = coast || !sea[j]; });
        if (!coast) continue;
        filled[i] = 0;
        heap.push(0, i);
    }
    while (!heap.empty()) {
        const int c = heap.pop();
        neighbours(c, [&](int j) {
            if (done[j]) return;
            done[j] = 1;
            filled[j] = static_cast<float>(std::max(static_cast<double>(z[j]), filled[c] + HYDRO::eps));
            parent[j] = c;
            order[count++] = j;
            heap.push(filled[j], j);
        });
    }
}

void Hydrology::accumulate(const std::vector<float>& rain) {
    std::fill(acc.begin(), acc.end(), 0.0f);
    for (int k = 0; k < count; k++) acc[order[k]] = rain[order[k]];
    for (int k = count - 1; k >= 0; k--) {
        const int i = order[k];
        acc[parent[i]] = static_cast<float>(static_cast<double>(acc[parent[i]]) + acc[i]);
    }
}

// Stream-power erosion (Braun & Willett 2013) with hillslope diffusion.
void Hydrology::erode(std::vector<float>& z, const std::vector<float>& rain) {
    const int n = w * h;
    auto land = [&](int i) { return in_zone[i] && !sea[i]; };
    std::vector<float> next(n);
    for (int it = 0; it < HYDRO::erosion_iterations; it++) {
        route(z);
        accumulate(rain);
        for (int k = 0; k < count; k++) {
            const int i = order[k], p = parent[i];
            const double zp = sea[p] ? 0 : z[p];
            const double f = HYDRO::erosion_k * std::pow(std::max(0.0, acc[i] * CELL_KM2 - HYDRO::channel_km2), HYDRO::erosion_m);
            z[i] = static_cast<float>((z[i] + f * zp) / (1 + f));
        }
        for (int i = 0; i < n; i++) {
            if (!land(i)) {
                next[i] = z[i];
                continue;
            }
            double sum = 0;
            int neighbour_count = 0;
            neighbours(i, [&](int j) {
                sum += land(j) ? z[j] : 0;
                neighbour_count++;
            });
            next[i] = static_cast<float>(z[i] + HYDRO::diffusion * (sum / neighbour_count - z[i]));
        }
        z = next;
    }
}

// Cubic B-spline over the 4x4 nearest cells, so diagonal valleys stay continuous troughs.
double Hydrology::sample(const std::vector<float>& values, double x, double y) const {
    const double fx = (x - x0) / CELL - 0.5, fy = (y - y0) / CELL - 0.5;
    const double i = std::floor(fx), j = std::floor(fy);
    const std::array<double, 4> bx = bspline(fx - i), by = bspline(fy - j);
    double s = 0;
    for (int dy = 0; dy < 4; dy++) {
        const int cy = std::clamp(static_cast<int>(j) - 1 + dy, 0, h - 1);
        for (int dx = 0; dx < 4; dx++) {
            const int cx = std::clamp(static_cast<int>(i) - 1 + dx, 0, w - 1);
            s += bx[dx] * by[dy] * values[cy * w + cx];
        }
    }
    return s;
}

double Hydrology::flow_km2(double x, double y) const {
    const double fx = (x - x0) / CELL - 0.5, fy = (y - y0) / CELL - 0.5;
    const int i = std::clamp(static_cast<int>(std::floor(fx)), 0, w - 2);
    const int j = std::clamp(static_cast<int>(std::floor(fy)), 0, h - 2);
    const double tx = std::clamp(fx - i, 0.0, 1.0), ty = std::clamp(fy - j, 0.0, 1.0);
    const int a = j * w + i;
    auto log_flow = [&](int c) { return std::log10(1 + acc[c] * CELL_KM2); };
    const double s = (1 - tx) * (1 - ty) * log_flow(a) + tx * (1 - ty) * log_flow(a + 1) +
        (1 - tx) * ty * log_flow(a + w) + tx * ty * log_flow(a + w + 1);
    return std::pow(10.0, s) - 1;
}

int Hydrology::nearest_cell_x(double x) const {
    return round_int((x - x0) / CELL - 0.5);
}

int Hydrology::nearest_cell_y(double y) const {
    return round_int((y - y0) / CELL - 0.5);
}

double Hydrology::lake_level(double x, double y) const {
    const int fx = nearest_cell_x(x), fy = nearest_cell_y(y);
    double level = -std::numeric_limits<double>::infinity();
    for (int dy = -1; dy <= 1; dy++) {
        for (int dx = -1; dx <= 1; dx++) {
            const int cx = fx + dx, cy = fy + dy;
            if (cx < 0 || cy < 0 || cx >= w || cy >= h) continue;
            const int c = cy * w + cx;
            if (!sea[c] && lake_id[c] >= 0) level = std::max(level, lake_levels[lake_id[c]]);
        }
    }
    return level;
}

Water Hydrology::water_at(double x, double y, double e) const {
    const double fx = (x - x0) / CELL - 0.5, fy = (y - y0) / CELL - 0.5;
    const int i = std::clamp(static_cast<int>(std::floor(fx)), 0, w - 2);
    const int j = std::clamp(static_cast<int>(std::floor(fy)), 0, h - 2);
    const int a = j * w + i;
    const bool sea_near = sea[a] || sea[a + 1] || sea[a + w] || sea[a + w + 1];
    if (sea_near && e <= 0) return Water::SEA;
    if (e < lake_level(x, y)) return Water::LAKE;
    if (e > 0) return Water::NONE;

    // Below sea level with no lake: open sea if the sea is within two cells, else a small inland lake.
    const int cx0 = nearest_cell_x(x), cy0 = nearest_cell_y(y);
    for (int dy = -2; dy <= 2; dy++) {
        for (int dx = -2; dx <= 2; dx++) {
            const int cx = cx0 + dx, cy = cy0 + dy;
            if (cx < 0 || cy < 0 || cx >= w || cy >= h) continue;
            if (sea[cy * w + cx]) return Water::SEA;
        }
    }
    return Water::LAKE;
}

std::vector<Type> Hydrology::cell_biomes(uint32_t p_seed) const {
    const int n = w * h;
    std::vector<Type> out(n, Type::NONE);
    auto z = [&](int j) { return j >= 0 && j < n && in_zone[j] && !sea[j] ? static_cast<double>(elev[j]) : 0.0; };
    for (int i = 0; i < n; i++) {
        if (!in_zone[i] || sea[i]) continue;
        const double slope = std::max(std::abs(z(i + 1) - z(i - 1)), std::abs(z(i + w) - z(i - w))) * 0.5 / CELL;
        const double temp = climate.temp[i], aridity = climate.precip[i] / potential_evaporation(temp);
        const BiomeSite s{elev[i], slope, slope, temp, aridity, ground_wetness(aridity, acc[i] * CELL_KM2, slope, 1), 1};
        out[i] = biome_at(p_seed, round_int(cell_x(i)), round_int(cell_y(i)), s);
    }
    return out;
}

}

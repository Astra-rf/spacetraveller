#include "world/overmap/overmap_terrain.h"

#include "world/overmap/overmap_noise.h"

#include <limits>

namespace overmap {

namespace {

namespace TERRAIN {
constexpr double warp_scale = 1400, warp_amp = 260;
constexpr double continent_scale = 4000, sea_level = -0.02;
constexpr double coast_scale = 260, coast_detail = 0.16;
constexpr double archipelago_scale = 2200, island_scale = 380;
constexpr double plains_height = 0.30, plains_reach = 0.30;
constexpr double hill_scale = 200, hill_height = 0.10;
constexpr double range_scale = 3200, range_warp = 260, range_width = 0.22;
constexpr double ridge_scale = 520, ridge_base = 0.12, ridge_height = 0.8;
constexpr double ocean_depth = 2.2, ocean_floor = -0.6;
}

namespace ZONE {
constexpr double lift = 0.12, lift_from = 300, lift_full = 1500;
constexpr double size = 5120, jitter = 0.5;
constexpr double warp_scale = 3000, warp_amp = 600;
constexpr double gap = 160, coast_noise = 260, coast_scale = 400, min_gap = 12, rise = 0.0006;
}

}

Terrain::Terrain(uint32_t p_seed) : world_seed(p_seed) {
    const double origin_x = CENTER_X - ZONE::size / 2, origin_y = CENTER_Y - ZONE::size / 2;
    const double lo = (1 - ZONE::jitter) / 2;
    for (int cy = -2; cy <= 2; cy++) {
        for (int cx = -2; cx <= 2; cx++) {
            if (!cx && !cy) continue;
            const double sx = origin_x + (cx + lo + ZONE::jitter * unit(world_seed, STREAM_ZONE, cx, cy, 1)) * ZONE::size;
            const double sy = origin_y + (cy + lo + ZONE::jitter * unit(world_seed, STREAM_ZONE, cx, cy, 2)) * ZONE::size;
            const double dx = sx - CENTER_X, dy = sy - CENTER_Y, len = std::hypot(dx, dy);
            plate_sides.push_back({dx / len, dy / len, len / 2});
        }
    }
}

double Terrain::edge_at(double x, double y) const {
    const double qx = x + ZONE::warp_amp * fbm(world_seed, x, y, ZONE::warp_scale, 2, 90);
    const double qy = y + ZONE::warp_amp * fbm(world_seed, x + 7100, y - 3300, ZONE::warp_scale, 2, 91);
    double edge = std::numeric_limits<double>::infinity();
    for (const Side& side : plate_sides) {
        edge = std::min(edge, side.d - (qx - CENTER_X) * side.nx - (qy - CENTER_Y) * side.ny);
    }
    return edge;
}

double Terrain::land_at(double x, double y, double wx, double wy) const {
    double land = fbm(world_seed, wx, wy, TERRAIN::continent_scale, 4, 72) +
        TERRAIN::coast_detail * fbm(world_seed, x, y, TERRAIN::coast_scale, 4, 80) - TERRAIN::sea_level;
    const double edge = edge_at(x, y);
    land += ZONE::lift * smooth_range(ZONE::lift_from, ZONE::lift_full, edge);

    const double shelf = smooth_range(-0.42, -0.12, land) * (1 - smooth_range(0, 0.12, land));
    if (shelf > 0) {
        const double arch = smooth_range(0, 0.3, fbm(world_seed, x, y, TERRAIN::archipelago_scale, 2, 73));
        if (arch > 0) {
            land += arch * shelf * 0.85 * std::max(0.0, fbm(world_seed, x, y, TERRAIN::island_scale, 5, 74) - 0.12);
        }
    }

    if (edge < ZONE::gap + ZONE::coast_noise + 2 / ZONE::rise) {
        const double shore = ZONE::coast_noise * fbm(world_seed, x, y, ZONE::coast_scale, 4, 92);
        land = std::min({land, ZONE::rise * (edge - ZONE::gap + shore), ZONE::rise * (edge - ZONE::min_gap)});
    }
    return land;
}

double Terrain::elevation_at(double x, double y) const {
    const double wx = x + TERRAIN::warp_amp * fbm(world_seed, x, y, TERRAIN::warp_scale, 3, 70);
    const double wy = y + TERRAIN::warp_amp * fbm(world_seed, x + 5200, y - 1300, TERRAIN::warp_scale, 3, 71);
    const double land = land_at(x, y, wx, wy);
    if (land <= 0) return std::max(TERRAIN::ocean_floor, land * TERRAIN::ocean_depth);

    double e = TERRAIN::plains_height * smooth_range(0, TERRAIN::plains_reach, land);
    const double hill = std::clamp((fbm(world_seed, x, y, TERRAIN::hill_scale, 4, 75, 0.42) + 0.6) / 1.2, 0.0, 1.0);
    e += TERRAIN::hill_height * hill * smooth_range(0, 0.06, land);

    const double rx = x + TERRAIN::range_warp * fbm(world_seed, x, y, 1500, 2, 76);
    const double ry = y + TERRAIN::range_warp * fbm(world_seed, x - 900, y + 4100, 1500, 2, 77);
    const double belt = 1 - std::abs(fbm(world_seed, rx, ry, TERRAIN::range_scale, 3, 78)) / TERRAIN::range_width;
    const double range = smooth_range(0, 0.6, belt) * smooth_range(0.03, 0.15, land);
    if (range > 0) {
        const double r = ridged(world_seed, rx, ry, TERRAIN::ridge_scale, 5, 79);
        e += range * (TERRAIN::ridge_base + TERRAIN::ridge_height * r * std::sqrt(r));
    }
    return e;
}

}

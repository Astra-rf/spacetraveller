#include "world/overmap/overmap_camps.h"

#include "world/overmap/overmap_biomes.h"
#include "world/overmap/overmap_grid.h"
#include "world/overmap/overmap_ground.h"
#include "world/overmap/overmap_sites.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace overmap {

namespace {

constexpr double RUINS[2] = {0.12, 0.45}; // share of strongholds in a ruin: on low ground, on hills
constexpr double HILLS[2] = {0.2, 0.45};  // elevation where the second share starts to count, and counts fully
constexpr double WOODS = 0.8;             // share of forest around a stronghold that makes it a hideout

bool same_region(int p_from, int p_to) {
    return std::floor(p_from / static_cast<double>(REGION)) == std::floor(p_to / static_cast<double>(REGION));
}

bool is_way(Type t) {
    return t == Type::TRAIL || t == Type::DIRT_ROAD || t == Type::STONE_ROAD;
}

// Chunks from a coordinate to the span of a camp, 0 inside.
int beyond(int p_at, int p_from, int p_size) {
    return p_at < p_from ? p_at - p_from : std::max(0, p_at - p_from - p_size + 1);
}

}

Type camp_type(uint32_t p_seed, const Site& p_site, Ground& p_ground) {
    switch (p_site.culture) {
        case Culture::NORTH: return Type::CLAN_VILLAGE;
        case Culture::DRY: return Type::STEPPE_CAMP;
        case Culture::JUNGLE: return Type::JUNGLE_VILLAGE;
        default: break;
    }
    const double hill = smooth_range(HILLS[0], HILLS[1], p_ground.site(p_site.x, p_site.y).e);
    if (unit(p_seed, STREAM_CITY, p_site.cell, 1) < RUINS[0] + (RUINS[1] - RUINS[0]) * hill) return Type::BANDIT_RUIN;
    constexpr int N = 16;
    int woods = 0;
    for (int k = 0; k < N; k++) {
        const double a = k * TAU / N, r = k % 2 ? 7 : 3;
        const int x = round_int(p_site.x + std::cos(a) * r), y = round_int(p_site.y + std::sin(a) * r);
        if (is_forest(biome_at(p_seed, x, y, p_ground.site(x, y)))) woods++;
    }
    return woods >= WOODS * N ? Type::BANDIT_HIDEOUT : Type::BANDIT_STRONGHOLD;
}

bool camp_fits_region(Type p_type, int p_x, int p_y) {
    const int n = camp_size(p_type);
    return same_region(p_x - 1, p_x + n) && same_region(p_y - 1, p_y + n);
}

std::array<int, 2> camp_front(Type p_type, int p_x, int p_y, int p_to_x, int p_to_y) {
    const int n = camp_size(p_type), dx = beyond(p_to_x, p_x, n), dy = beyond(p_to_y, p_y, n);
    // An even side has two middle chunks.
    auto middle = [n](int from, int to) { return std::clamp(to, from + (n - 1) / 2, from + n / 2); };
    if (std::abs(dx) > std::abs(dy)) return {dx < 0 ? p_x - 1 : p_x + n, middle(p_y, p_to_y)};
    return {middle(p_x, p_to_x), dy < 0 ? p_y - 1 : p_y + n};
}

void layout_camp(Grid& g, Type p_type, const Site& p_site, int ox, int oy) {
    const int n = camp_size(p_type), cx = p_site.x - ox - n / 2, cy = p_site.y - oy - n / 2;
    std::vector<std::array<int, 2>> spots;
    for (int dy = -CAMP_ROOM; dy <= CAMP_ROOM; dy++) {
        for (int dx = -CAMP_ROOM; dx <= CAMP_ROOM; dx++) {
            if (camp_fits_region(p_type, cx + dx + ox, cy + dy + oy)) spots.push_back({dx, dy});
        }
    }
    std::stable_sort(spots.begin(), spots.end(), [](const auto& a, const auto& b) {
        return a[0] * a[0] + a[1] * a[1] < b[0] * b[0] + b[1] * b[1];
    });
    const auto spot = std::find_if(spots.begin(), spots.end(), [&](const auto& s) {
        for (int y = cy + s[1] - 1; y <= cy + s[1] + n; y++) {
            for (int x = cx + s[0] - 1; x <= cx + s[0] + n; x++) {
                const Type here = g.get(x, y);
                if (here != Type::NONE && here != Type::TRAIL) return false;
            }
        }
        return true;
    });
    if (spot == spots.end()) return;
    const int x0 = cx + (*spot)[0], y0 = cy + (*spot)[1];
    for (int y = y0; y < y0 + n; y++) {
        for (int x = x0; x < x0 + n; x++) g.set(x, y, p_type);
    }

    // The trail that led to the site now ends at the gate.
    std::array<int, 2> way{x0 + n / 2, y0 + n};
    int nearest = 2 * g.size;
    for (int y = 0; y < g.size; y++) {
        for (int x = 0; x < g.size; x++) {
            const int d = std::abs(beyond(x, x0, n)) + std::abs(beyond(y, y0, n));
            if (is_way(g.get(x, y)) && d < nearest) {
                nearest = d;
                way = {x, y};
            }
        }
    }
    const std::array<int, 2> front = camp_front(p_type, x0, y0, way[0], way[1]);
    trace_line(front[0], front[1], way[0], way[1], [&](int x, int y) {
        const Type here = g.get(x, y);
        if (here == Type::NONE) g.set(x, y, Type::TRAIL);
        if (here == Type::RIVER) g.set(x, y, Type::FORD);
    });
}

}

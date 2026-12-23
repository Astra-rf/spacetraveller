#include "world/overmap/overmap_sites.h"

#include "world/overmap/overmap_biomes.h"
#include "world/overmap/overmap_climate.h"
#include "world/overmap/overmap_ground.h"
#include "world/overmap/overmap_hydrology.h"
#include "world/overmap/overmap_names.h"
#include "world/overmap/overmap_noise.h"
#include "world/overmap/overmap_rivers.h"
#include "world/overmap/overmap_wetlands.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <unordered_set>

namespace overmap {

namespace {

constexpr double INF = std::numeric_limits<double>::infinity();
constexpr int TYPES = static_cast<int>(SiteType::COUNT);
constexpr double TROPIC = 20, JUNGLE_WET = 0.85;

struct SiteRule {
    double count[2];   // sites per PER_TILES land tiles
    double spacing[2]; // wanted chunks to the nearest site of the type, and the least accepted
    int radius[2];
    double min_land;   // smallest landmass, in tiles, that can have one
};

constexpr SiteRule RULES[TYPES] = {
    {{4, 6}, {1500, 600}, {24, 44}, 12},
    {{15, 25}, {560, 260}, {10, 17}, 3},
    {{80, 120}, {170, 90}, {4, 8}, 0.4},
    {{10, 15}, {600, 300}, {5, 8}, 3},
    {{8, 12}, {800, 350}, {8, 14}, 3},
};

namespace SETTLEMENTS {
constexpr double per_tiles = 250;
constexpr double frontier = 0.15; // share of towns and villages that go to empty country
constexpr double luck = 0.25;
constexpr double flat[2] = {0.002, 0.007};
constexpr double room = 0.4;      // least share of a city's or town's area that has to be land
constexpr double steep = 0.008;
}

int index_of(SiteType t) {
    return static_cast<int>(t);
}

}

Settlements::Settlements(uint32_t p_seed, const Hydrology& p_hydrology, const Rivers& p_rivers, Ground& p_ground,
        const std::vector<Type>& p_cell_biomes) :
        seed(p_seed),
        hydrology(p_hydrology),
        ground(p_ground) {
    choose(survey(p_rivers), p_cell_biomes);
}

Settlements::Survey Settlements::survey(const Rivers& p_rivers) const {
    const Hydrology& h = hydrology;
    const int W = h.w, H = h.h, n = W * H, C = Hydrology::CELL;
    const std::vector<uint8_t>& is_river = p_rivers.river_cells();
    auto land = [&](int i) { return i >= 0 && i < n && h.in_zone[i] && !h.sea[i]; };
    auto dry = [&](int i) { return land(i) && h.lake_id[i] < 0; };
    auto at = [&](int i) { return land(i) ? static_cast<double>(h.elev[i]) : 0.0; };
    auto around = [&](int i, int r, auto fn) {
        const int x = i % W, y = i / W;
        for (int b = std::max(0, y - r); b <= std::min(H - 1, y + r); b++) {
            for (int a = std::max(0, x - r); a <= std::min(W - 1, x + r); a++) fn(b * W + a);
        }
    };

    Survey s;
    s.land.assign(n, 0);
    s.mouth.assign(n, 0);
    s.ford.assign(n, 0);
    s.fork.assign(n, 0);
    s.slope.assign(n, 0);
    s.fertile.assign(n, 0);
    s.river.assign(n, 0);
    s.coast.assign(n, 0);
    s.landmass.assign(n, -1);

    // Connected land, each with its area in tiles. Roads never leave one.
    for (int start = 0; start < n; start++) {
        if (!land(start) || s.landmass[start] >= 0) continue;
        const int id = static_cast<int>(s.land_tiles.size());
        std::vector<int> cells{start};
        s.landmass[start] = id;
        for (size_t q = 0; q < cells.size(); q++) {
            around(cells[q], 1, [&](int j) {
                if (land(j) && s.landmass[j] < 0) {
                    s.landmass[j] = id;
                    cells.push_back(j);
                }
            });
        }
        s.land_tiles.push_back(static_cast<double>(cells.size()) * C * C / (REGION * REGION));
    }
    for (const auto& [fx, fy] : p_rivers.fords()) {
        const int x = static_cast<int>(std::floor((fx - h.x0) / C)), y = static_cast<int>(std::floor((fy - h.y0) / C));
        if (x >= 0 && y >= 0 && x < W && y < H) s.ford[y * W + x] = 1;
    }
    std::vector<uint8_t> inflows(n, 0);
    for (int i = 0; i < n; i++) {
        if (is_river[i] && h.parent[i] >= 0) inflows[h.parent[i]]++;
    }
    for (int i = 0; i < n; i++) {
        if (!dry(i)) continue;
        s.land[i] = 1;
        s.slope[i] = static_cast<float>(std::max(std::abs(at(i + 1) - at(i - 1)), std::abs(at(i + W) - at(i - W))) / (2 * C));
        // The biggest river within a cell, 0..1 from a brook to a main river.
        double km2 = 0, water = 0;
        int sea_cells = 0;
        around(i, 1, [&](int j) {
            if (is_river[j]) {
                km2 = std::max(km2, h.acc[j] * Hydrology::CELL_KM2);
                if (inflows[j] > 1) s.fork[i] = 1;
                if (h.parent[j] >= 0 && h.sea[h.parent[j]] && h.acc[j] * Hydrology::CELL_KM2 > 40) s.mouth[i] = 1;
            }
            if (land(j) && h.lake_id[j] >= 0) water = 0.5;
            if (s.ford[j] & 1) s.ford[i] |= 2;
        });
        s.river[i] = static_cast<float>(std::max(water, smooth_range(0.5, 2.6, std::log10(1 + km2))));
        // Coast: sea within 2 cells, best in a bay rather than on an open headland.
        around(i, 2, [&](int j) {
            if (h.sea[j]) sea_cells++;
        });
        s.coast[i] = sea_cells ? static_cast<float>(0.4 + 0.6 * smooth_range(2, 7, sea_cells) * (1 - smooth_range(13, 18, sea_cells))) : 0.0f;
        // Fertile: warm enough and not parched (rivers water dry land), a little less in rainforest.
        const double t = h.climate.temp[i], ai = h.climate.precip[i] / potential_evaporation(t);
        s.fertile[i] = static_cast<float>(smooth_range(0, 7, t) * (1 - 0.4 * smooth_range(23, 28, t)) *
            std::max(smooth_range(0.2, 0.65, ai), 0.7 * s.river[i]));
    }
    s.near.resize(n);
    s.farmland.resize(n);
    for (int i = 0; i < n; i++) {
        s.near[i] = s.land[i] ? s.slope[i] : land(i) ? 0.01f : 0.0f;
        s.farmland[i] = static_cast<float>(s.fertile[i] * (1 - smooth_range(0.004, 0.01, s.slope[i])));
    }
    box_blur(s.near, W, H, 2);
    box_blur(s.farmland, W, H, 8);
    return s;
}

void Settlements::choose(const Survey& S, const std::vector<Type>& p_cell_biomes) {
    const Hydrology& h = hydrology;
    const int n = static_cast<int>(S.land.size());
    std::vector<int> cells;
    for (int i = 0; i < n; i++) {
        if (S.land[i] && S.slope[i] < SETTLEMENTS::steep) cells.push_back(i);
    }
    double land_tiles = 0;
    for (double t : S.land_tiles) land_tiles += t;
    auto flat = [&](int i) { return 1 - smooth_range(SETTLEMENTS::flat[0], SETTLEMENTS::flat[1], S.near[i]); };

    // Distance from every cell to the nearest site of each type, kept up to date as sites are added.
    std::array<std::vector<double>, TYPES> away;
    for (std::vector<double>& d : away) d.assign(n, INF);
    auto nearest = [&](int i, std::initializer_list<SiteType> types) {
        double d = INF;
        for (SiteType t : types) d = std::min(d, away[index_of(t)][i]);
        return d;
    };
    auto add = [&](SiteType type, int i, int x, int y, Culture culture) {
        const SiteRule& r = RULES[index_of(type)];
        const int k = static_cast<int>(list.size());
        const int radius = round_int(r.radius[0] + (r.radius[1] - r.radius[0]) * unit(seed, STREAM_SETTLEMENT, k, 0, 4));
        list.push_back({type, "", x, y, radius, i, S.landmass[i], culture});
        std::vector<double>& d = away[index_of(type)];
        for (int c : cells) d[c] = std::min(d[c], std::hypot(h.cell_x(c) - x, h.cell_y(c) - y));
    };
    // score(i): 0..1 suitability. apart: least distance to sites of each other type.
    using Apart = std::array<double, TYPES>;
    auto choose_type = [&](SiteType type, const std::function<double(int)>& score, const Apart& apart, double share,
                               Culture culture = Culture::NONE) {
        const int t = index_of(type);
        const SiteRule& R = RULES[t];
        const double roll = R.count[0] + unit(seed, STREAM_SETTLEMENT, t, 5) * (R.count[1] - R.count[0]);
        int left = std::max(1, round_int(roll * share * land_tiles / SETTLEMENTS::per_tiles));
        if (type == SiteType::CITY) left = std::max(3, left);
        std::vector<std::pair<double, int>> ranked;
        for (int i : cells) {
            if (S.land_tiles[S.landmass[i]] < R.min_land) continue;
            const double s = score(i);
            if (s <= 0.03) continue;
            ranked.emplace_back(s * (1 + SETTLEMENTS::luck * (2 * unit(seed, STREAM_SETTLEMENT, i, t) - 1)), i);
        }
        std::sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) {
            return a.first != b.first ? a.first > b.first : a.second < b.second;
        });
        const bool needs_room = type == SiteType::CITY || type == SiteType::TOWN;
        for (double gap = R.spacing[0]; left > 0 && gap >= R.spacing[1]; gap *= 0.85) {
            for (const auto& [score_i, i] : ranked) {
                if (left <= 0) break;
                bool crowded = false;
                for (int q = 0; q < TYPES && !crowded; q++) crowded = away[q][i] < (q == t ? gap : apart[q]);
                if (crowded) continue;
                const Spot spot = refine(i);
                if (!spot.found) continue;
                if (needs_room && room_at(spot.x, spot.y, (R.radius[0] + R.radius[1]) / 2.0) < SETTLEMENTS::room) continue;
                add(type, i, spot.x, spot.y, culture);
                left--;
            }
        }
    };
    auto apart = [](double city, double town, double village, double barbarian) {
        Apart a{};
        a[index_of(SiteType::CITY)] = city;
        a[index_of(SiteType::TOWN)] = town;
        a[index_of(SiteType::VILLAGE)] = village;
        a[index_of(SiteType::BARBARIAN)] = barbarian;
        return a;
    };
    auto aridity = [&](int i) { return h.climate.precip[i] / potential_evaporation(h.climate.temp[i]); };

    // Trade: rivers, harbours, river mouths, crossings. What makes a place grow.
    auto trade = [&](int i) {
        return std::min(1.0, 0.2 + 0.4 * S.river[i] + 0.3 * S.coast[i] + 0.25 * S.mouth[i] + 0.15 * S.fork[i] + (S.ford[i] ? 0.1 : 0));
    };
    choose_type(SiteType::CITY, [&](int i) { return flat(i) * std::sqrt(S.farmland[i]) * trade(i); }, apart(0, 0, 0, 0), 1);
    choose_type(SiteType::TOWN, [&](int i) {
        return flat(i) * (0.25 + 0.75 * S.farmland[i]) * smooth_range(0, 0.25, S.farmland[i]) * trade(i);
    }, apart(330, 0, 0, 0), 1 - SETTLEMENTS::frontier);
    // Frontier: by fresh water or the sea, far from everything else, whatever the climate.
    auto frontier = [&](int i, double far) {
        return flat(i) * std::max<double>(S.river[i], 0.7 * S.coast[i]) * smooth_range(-5, 1, h.climate.temp[i]) *
            smooth_range(far * 0.6, far * 1.2, nearest(i, {SiteType::CITY, SiteType::TOWN, SiteType::VILLAGE}));
    };
    choose_type(SiteType::TOWN, [&](int i) { return frontier(i, 700); }, apart(500, 0, 0, 0), SETTLEMENTS::frontier);

    // Barbarians: wild country far from cities, each culture in its own climate.
    auto culture_of = [&](int i) {
        const double t = h.climate.temp[i], ai = aridity(i);
        return t < 4.5 ? Culture::NORTH : t > TROPIC && ai >= JUNGLE_WET ? Culture::JUNGLE : ai < 0.5 && t > 9 ? Culture::DRY : Culture::NONE;
    };
    for (Culture culture : {Culture::NORTH, Culture::DRY, Culture::JUNGLE}) {
        choose_type(SiteType::BARBARIAN, [&](int i) {
            if (flat(i) == 0 || culture_of(i) != culture) return 0.0;
            return flat(i) * (0.5 + 0.5 * S.river[i]) * smooth_range(350, 800, nearest(i, {SiteType::CITY})) *
                smooth_range(200, 500, nearest(i, {SiteType::TOWN}));
        }, apart(350, 200, 0, 0), 1.0 / 3, culture);
    }

    // Villages: farmland, thicker around cities and towns; a few fishing and hill villages beyond.
    choose_type(SiteType::VILLAGE, [&](int i) {
        return flat(i) * (0.08 + 0.92 * S.fertile[i]) * (0.45 + 0.35 * S.river[i] + 0.2 * S.coast[i]) *
            (0.55 + 0.45 * std::exp(-nearest(i, {SiteType::CITY, SiteType::TOWN}) / 350));
    }, apart(120, 75, 0, 300), 1 - SETTLEMENTS::frontier);
    choose_type(SiteType::VILLAGE, [&](int i) { return frontier(i, 400); }, apart(300, 200, 0, 200), SETTLEMENTS::frontier);

    // Strongholds: woods and hills within raiding distance of villages, but not next door.
    auto cover = [&](int i) {
        const Type b = p_cell_biomes[i];
        if (is_forest(b)) return 1.0;
        return b == Type::SCRUB || b == Type::HEATH || b == Type::BARE_ROCK || b == Type::BOG ? 0.6 : 0.2;
    };
    choose_type(SiteType::STRONGHOLD, [&](int i) {
        const double d = nearest(i, {SiteType::VILLAGE, SiteType::TOWN});
        const double reach = d < 130 ? 0 : (1 - smooth_range(250, 700, d)) * smooth_range(220, 450, nearest(i, {SiteType::CITY}));
        return reach <= 0.03 ? 0 : cover(i) * (0.5 + 0.5 * smooth_range(0.001, 0.004, S.near[i])) * reach;
    }, apart(220, 150, 130, 300), 1);

    std::unordered_set<std::string> used;
    for (size_t k = 0; k < list.size(); k++) {
        Site& p = list[k];
        const int i = p.cell;
        const double t = h.climate.temp[i], ai = aridity(i);
        NameFlavour flavour = NameFlavour::TEMPERATE;
        if (p.type == SiteType::STRONGHOLD) flavour = NameFlavour::STRONGHOLD;
        else if (p.culture == Culture::NORTH) flavour = NameFlavour::COLD;
        else if (p.culture == Culture::DRY) flavour = NameFlavour::DRY;
        else if (p.culture == Culture::JUNGLE) flavour = NameFlavour::TROPICAL;
        else if (t < 5) flavour = NameFlavour::COLD;
        else if (t > TROPIC && ai > 0.4) flavour = NameFlavour::TROPICAL;
        else if (ai < 0.45 && t > 13) flavour = NameFlavour::DRY;
        const NamePlace place{flavour, S.ford[i] > 0, S.river[i] > 0.35, S.coast[i] > 0, S.mouth[i] > 0, h.elev[i] > 0.35};
        p.name = settlement_name(seed, static_cast<int>(k), place, used);
    }
}

// Share of the circle of radius r around a spot that it reaches without meeting the sea or a lake.
double Settlements::room_at(int x, int y, double r) {
    constexpr int N = 24;
    double room = 0;
    for (int k = 0; k < N; k++) {
        const double c = std::cos(k * TAU / N), s = std::sin(k * TAU / N);
        double d = 2;
        while (d < r && ground.road(round_int(x + c * d), round_int(y + s * d)).water != RoadWater::SEA) d += 2;
        room += std::pow(std::min(1.0, d / r), 2) / N;
    }
    return room;
}

// The best chunk in and just around the cell: level and off the river's floodplain and the tidal
// flats, so a settlement stands beside its water, not in it.
Settlements::Spot Settlements::refine(int p_cell) {
    if (auto it = spots.find(p_cell); it != spots.end()) return it->second;
    constexpr int OFFSETS[5] = {0, -5, 5, -10, 10};
    Spot best{false, 0, 0};
    double least = INF;
    for (int dy : OFFSETS) {
        for (int dx : OFFSETS) {
            const int x = round_int(hydrology.cell_x(p_cell) + dx), y = round_int(hydrology.cell_y(p_cell) + dy);
            const RiverSample g = ground.sample(x, y);
            const double e = g.e;
            if (e <= 0.001 || ground.under_water(x, y, e)) continue;
            const double wet = std::max({g.flood, g.delta, g.mouth < MOUTH_REACH && e < SALT_MARSH::max_e ? 0.5 : 0.0,
                e - ground.lake_level(x, y) < MARSH::lake_rise ? 0.5 : 0.0});
            const double cost = wet + 0.002 * std::hypot(dx, dy);
            if (cost >= least) continue;
            const double slope = std::max({std::abs(ground.height(x + 3, y) - e), std::abs(ground.height(x, y + 3) - e),
                                     std::abs(ground.height(x - 3, y) - e), std::abs(ground.height(x, y - 3) - e)}) / 3;
            if (cost + slope * 50 < least) {
                least = cost + slope * 50;
                best = {true, x, y};
            }
        }
    }
    spots.emplace(p_cell, best);
    return best;
}

const Site* Settlements::start_site() const {
    const Site* best = nullptr;
    double least = INF;
    for (bool cities_only : {true, false}) {
        for (const Site& p : list) {
            if (cities_only && p.type != SiteType::CITY) continue;
            const double d = std::hypot(p.x - CENTER_X, p.y - CENTER_Y);
            if (d < least) {
                least = d;
                best = &p;
            }
        }
        if (best) break;
    }
    return best;
}

}

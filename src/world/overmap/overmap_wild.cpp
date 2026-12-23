#include "world/overmap/overmap_wild.h"

#include "world/overmap/overmap_biomes.h"
#include "world/overmap/overmap_grid.h"
#include "world/overmap/overmap_ground.h"
#include "world/overmap/overmap_roads.h"
#include "world/overmap/overmap_sites.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_set>

namespace overmap {

namespace {

namespace ROAD_CAMPS {
constexpr int every = 110;      // chunks of road per candidate
constexpr int ends = 30;        // none this near the end of a road, where others meet it
constexpr double woods = 0.8, open = 0.3; // share of candidates kept, by where they hide
constexpr int off[2] = {4, 10}; // how far from the road
constexpr double settled[2] = {15, 45}; // none within this many chunks of a settlement's edge, no effect beyond
constexpr double stronghold = 40;       // none this near a stronghold or barbarian settlement
constexpr double roadblock = 0.35;      // share of camps that narrow the road with log barriers
constexpr int tents[2] = {3, 5};
}

// Points of interest: one candidate per square cell of `spacing` chunks, kept by a roll against
// density x suitability and only if no stronger one of its type lies within `spacing`.
// density: count per region-sized area of fully suitable ground.
constexpr double ENTRANCE_DENSITY = 0.2;

struct EntranceSite {
    BiomeSite s;
    Type ground;
    double forest, settled, clear;
};

struct EntranceRule {
    Type type;
    int spacing;
    double density;
    double (*suit)(const EntranceSite&);
};

double below_mountains(const EntranceSite& p) {
    return smooth_range(TREELINE - 0.5, TREELINE + 1.5, p.s.temp);
}

double in_forest(const EntranceSite& p) {
    return is_forest(p.ground) ? 1 : 0;
}

const EntranceRule ENTRANCES[] = {
    // Crypts near settlements; a few old ones out in the wilds.
    {Type::CRYPT_ENTRANCE, 13, 170, [](const EntranceSite& p) { return below_mountains(p) * (0.3 + 0.7 * (1 - smooth_range(30, 150, p.settled))); }},
    // Spiders deep inside forest patches.
    {Type::SPIDER_CAVE_ENTRANCE, 18, 120, [](const EntranceSite& p) { return in_forest(p) * smooth_range(0.58, 0.7, p.forest) * below_mountains(p); }},
    // Goblins in the mountains, on steep ground; few up in the snow.
    {Type::GOBLIN_CAVE_ENTRANCE, 12, 310, [](const EntranceSite& p) {
         return (1 - smooth_range(TREELINE, TREELINE + 3, p.s.temp)) * (0.4 + 0.6 * smooth_range(0.004, 0.012, p.s.slope)) *
             (1 - 0.7 * (1 - smooth_range(SNOWLINE - 1, SNOWLINE + 1, p.s.temp)));
     }},
    // Bears in forested hills.
    {Type::BEAR_CAVE_ENTRANCE, 20, 105, [](const EntranceSite& p) { return in_forest(p) * smooth_range(0.28, 0.42, p.s.e) * below_mountains(p); }},
    // Mines in rocky hills and the lower mountains.
    {Type::MINE_ENTRANCE, 24, 80, [](const EntranceSite& p) {
         return smooth_range(0.4, 0.55, p.s.e) * (1 - smooth_range(0.8, 0.92, p.s.e)) * (0.5 + 0.5 * smooth_range(0.003, 0.01, p.s.slope));
     }},
};

}

WildSites::WildSites(uint32_t p_seed, Ground& p_ground, const std::vector<Site>& p_sites, RoadNetwork& p_roads, Towns& p_towns) :
        seed(p_seed),
        ground(p_ground),
        sites(p_sites),
        roads(p_roads),
        towns(p_towns) {
}

// Candidate k of a road looks for a dry hiding place a few chunks off it, best in the woods, and
// is kept by a roll that favours woods and the country between settlements.
const WildSites::RoadCamp& WildSites::road_camp(size_t p_road, int p_k) {
    const int64_t key = static_cast<int64_t>(p_road) * 100000 + p_k;
    if (auto it = camps.find(key); it != camps.end()) return it->second;
    RoadCamp& c = camps[key];
    c.found = false;
    const Road& road = roads.roads()[p_road];
    const std::vector<RoadNetwork::Tile>& route = roads.route(p_road, towns);
    const int n = static_cast<int>(route.size());
    c.seed = hash(seed, STREAM_FEATURE, 91, road.cells[0], road.cells[1], road.cells.back(), p_k);
    const int at = static_cast<int>(std::floor((p_k + 0.2 + 0.6 * unit(c.seed, 1)) * ROAD_CAMPS::every));
    if (at < ROAD_CAMPS::ends || at >= n - ROAD_CAMPS::ends) return c;
    const int rx = route[at].x, ry = route[at].y;
    const double ax = route[at - 6].x, ay = route[at - 6].y, bx = route[at + 6].x, by = route[at + 6].y;
    const double span = std::hypot(bx - ax, by - ay), len = span > 0 ? span : 1;
    const double nx = -(by - ay) / len, ny = (bx - ax) / len;

    double calm = 1;
    for (const Site& p : sites) {
        const double d = std::hypot(rx - p.x, ry - p.y) - p.radius;
        if (p.type != SiteType::STRONGHOLD && p.type != SiteType::BARBARIAN) {
            calm = std::min(calm, smooth_range(ROAD_CAMPS::settled[0], ROAD_CAMPS::settled[1], d));
        } else if (d < ROAD_CAMPS::stronghold) {
            return c;
        }
    }
    const double roll = unit(c.seed, 2);
    if (roll >= ROAD_CAMPS::woods * calm) return c;

    const int near_from = std::max(0, at - 40), near_to = std::min(n, at + 40);
    auto near_road = [&](auto close) {
        for (int i = near_from; i < near_to; i++) {
            if (close(route[i].x, route[i].y)) return true;
        }
        return false;
    };
    bool found = false, woods = false;
    double most = 0;
    for (int side : {-1, 1}) {
        for (int d = ROAD_CAMPS::off[0]; d <= ROAD_CAMPS::off[1]; d += 2) {
            const int x = round_int(rx + nx * side * d), y = round_int(ry + ny * side * d);
            if (near_road([&](int qx, int qy) { return std::hypot(qx - x, qy - y) < ROAD_CAMPS::off[0] - 0.6; })) continue;
            bool wet = false;
            for (const auto& [a, b] : {std::array<int, 2>{0, 0}, {-1, -1}, {1, -1}, {-1, 1}, {1, 1}}) {
                wet = wet || ground.road(x + a, y + b).water != RoadWater::NONE;
            }
            if (wet) continue;
            const BiomeSite s = ground.site(x, y);
            if (s.e <= 0.002) continue;
            const Type biome = biome_at(seed, x, y, s);
            if (biome == Type::BARE_ROCK || biome == Type::SNOWFIELD || biome == Type::BOG) continue;
            const double score = (is_forest(biome) ? 1 : 0.3) * (1 + 0.3 * unit(c.seed, 3, side, d));
            if (score > most) {
                most = score;
                found = true;
                woods = is_forest(biome);
                c.x = x;
                c.y = y;
            }
        }
    }
    if (!found || roll >= (woods ? ROAD_CAMPS::woods : ROAD_CAMPS::open) * calm) return c;
    c.found = true;

    // The footpath stops just short of the road, so it has to be found.
    const int steps = static_cast<int>(std::ceil(std::hypot(c.x - rx, c.y - ry) * 2));
    for (int t = 0; t <= steps; t++) {
        const int x = round_int(c.x + (rx - c.x) * static_cast<double>(t) / steps);
        const int y = round_int(c.y + (ry - c.y) * static_cast<double>(t) / steps);
        if (near_road([&](int qx, int qy) { return std::abs(qx - x) + std::abs(qy - y) < 3; })) break;
        c.path.push_back({x, y});
    }
    // Log barriers on both sides of a straight bit of the road.
    if (unit(c.seed, 4) < ROAD_CAMPS::roadblock) {
        for (int t = 0; t < 6 && c.barriers.empty(); t++) {
            const RoadNetwork::Tile &p = route[at + t - 1], &q = route[at + t], &r = route[at + t + 1];
            const bool across = r.x != p.x, along = r.y != p.y;
            if (across == along) continue;
            if (across) {
                c.barriers = {{q.x, q.y - 1}, {q.x, q.y + 1}};
            } else {
                c.barriers = {{q.x - 1, q.y}, {q.x + 1, q.y}};
            }
        }
    }
    return c;
}

void WildSites::place_road_camps(Grid& g, int ox, int oy) {
    const int M = ROAD_CAMPS::off[1] + 8, S = g.size, far = 48 + M;
    auto put = [&](int x, int y, Type v) {
        if (g.get(x - ox, y - oy) == Type::NONE) g.set(x - ox, y - oy, v);
    };
    auto is_near = [&](const RoadNetwork::Tile& t) { return t.x >= ox - M && t.y >= oy - M && t.x < ox + S + M && t.y < oy + S + M; };
    const std::vector<Road>& list = roads.roads();
    for (size_t r = 0; r < list.size(); r++) {
        if (list[r].kind == RoadKind::TRAIL) continue;
        const std::array<double, 4>& b = list[r].box;
        if (b[2] < ox - far || b[3] < oy - far || b[0] > ox + S + far || b[1] > oy + S + far) continue;
        const int n = static_cast<int>(roads.route(r, towns).size());
        for (int k = 0; k * ROAD_CAMPS::every < n; k++) {
            // Only candidates whose stretch of road passes near the grid.
            bool near = false;
            const std::vector<RoadNetwork::Tile>& route = roads.route(r, towns);
            for (int i = k * ROAD_CAMPS::every; i < std::min(n, (k + 1) * ROAD_CAMPS::every) && !near; i += 4) near = is_near(route[i]);
            if (!near) continue;
            const RoadCamp& c = road_camp(r, k);
            if (!c.found) continue;
            // Tents, a store and a footpath around the middle.
            const int tents = ROAD_CAMPS::tents[0] + static_cast<int>(std::floor(unit(c.seed, 6) * (ROAD_CAMPS::tents[1] - ROAD_CAMPS::tents[0] + 1)));
            std::unordered_set<int64_t> on_path;
            for (const auto& [x, y] : c.path) on_path.insert(pack_xy(x, y));
            put(c.x, c.y, Type::BANDIT_CAMP);
            std::vector<std::array<int, 2>> spots;
            for (const auto& s : {std::array<int, 2>{-1, -1}, {1, -1}, {-1, 1}, {1, 1}, {0, -1}, {0, 1}, {-1, 0}, {1, 0}}) {
                if (!on_path.count(pack_xy(c.x + s[0], c.y + s[1]))) spots.push_back(s);
            }
            std::stable_sort(spots.begin(), spots.end(), [&](const auto& p, const auto& q) {
                return unit(c.seed, 5, p[0], p[1]) < unit(c.seed, 5, q[0], q[1]);
            });
            for (int i = 0; i < static_cast<int>(spots.size()); i++) {
                const Type v = i < tents ? Type::SHACK : i == tents && tents > ROAD_CAMPS::tents[0] ? Type::LOOT_STORE : Type::TRAMPLED_EARTH;
                put(c.x + spots[i][0], c.y + spots[i][1], v);
            }
            for (const auto& [x, y] : c.path) put(x, y, Type::TRAIL);
            for (const auto& [x, y] : c.barriers) put(x, y, Type::LOG_WALL);
        }
    }
}

void WildSites::place_entrances(Grid& g, int ox, int oy) {
    auto site_at = [&](int x, int y) {
        EntranceSite p{ground.site(x, y), Type::OCEAN, 0, std::numeric_limits<double>::infinity(), 1};
        if (p.s.e > 0) p.ground = biome_at(seed, x, y, p.s);
        p.forest = forest_density(seed, x, y);
        // settled: chunks to the edge of the nearest city, town or village. clear: 0 in and right
        // around any settlement, leaving room for its farmland, 1 farther out.
        for (const Site& q : sites) {
            const double d = std::hypot(x - q.x, y - q.y);
            if (q.type == SiteType::CITY || q.type == SiteType::TOWN || q.type == SiteType::VILLAGE) p.settled = std::min(p.settled, d - q.radius);
            p.clear = std::min(p.clear, smooth_range(1.2 * q.radius + 4, 1.8 * q.radius + 10, d));
        }
        return p;
    };
    for (const EntranceRule& rule : ENTRANCES) {
        const uint32_t k = static_cast<uint32_t>(rule.type);
        const int S = rule.spacing;
        const double chance = ENTRANCE_DENSITY * rule.density * S * S / (REGION * REGION);
        struct Candidate {
            int x, y;
            bool ok;
            uint32_t prio;
        };
        std::unordered_map<int64_t, Candidate> memo;
        auto candidate = [&](int cx, int cy) -> const Candidate& {
            auto [it, added] = memo.try_emplace(pack_xy(cx, cy));
            Candidate& c = it->second;
            if (!added) return c;
            c.x = cx * S + static_cast<int>(std::floor(unit(seed, STREAM_FEATURE, k, cx, cy, 1) * S));
            c.y = cy * S + static_cast<int>(std::floor(unit(seed, STREAM_FEATURE, k, cx, cy, 2) * S));
            const double roll = unit(seed, STREAM_FEATURE, k, cx, cy, 3);
            c.ok = false;
            if (roll < chance) {
                const EntranceSite p = site_at(c.x, c.y);
                c.ok = p.s.e > 0 && roll < chance * rule.suit(p) * p.clear;
            }
            c.prio = hash(seed, STREAM_FEATURE, k, cx, cy, 4);
            return c;
        };
        auto cell = [S](int v) { return static_cast<int>(std::floor(v / static_cast<double>(S))); };
        for (int cy = cell(oy); cy <= cell(oy + g.size - 1); cy++) {
            for (int cx = cell(ox); cx <= cell(ox + g.size - 1); cx++) {
                const Candidate c = candidate(cx, cy);
                if (!c.ok || c.x < ox || c.y < oy || c.x >= ox + g.size || c.y >= oy + g.size) continue;
                bool beaten = false;
                for (int dy = -1; dy <= 1 && !beaten; dy++) {
                    for (int dx = -1; dx <= 1 && !beaten; dx++) {
                        if (!dx && !dy) continue;
                        const Candidate& r = candidate(cx + dx, cy + dy);
                        beaten = r.ok && r.prio > c.prio && std::hypot(r.x - c.x, r.y - c.y) < S;
                    }
                }
                if (!beaten && g.get(c.x - ox, c.y - oy) == Type::NONE) g.set(c.x - ox, c.y - oy, rule.type);
            }
        }
    }
}

}

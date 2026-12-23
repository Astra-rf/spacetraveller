#include "world/overmap/overmap_roads.h"

#include "world/overmap/overmap_curve.h"
#include "world/overmap/overmap_grid.h"
#include "world/overmap/overmap_heap.h"
#include "world/overmap/overmap_hydrology.h"
#include "world/overmap/overmap_noise.h"
#include "world/overmap/overmap_rivers.h"
#include "world/overmap/overmap_sites.h"
#include "world/overmap/overmap_towns.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

namespace overmap {

namespace {

constexpr double INF = std::numeric_limits<double>::infinity();
constexpr double SQRT2 = 1.4142135623730951;

namespace ROADS {
constexpr int stone_town = 14;   // towns of at least this radius get a stone road
constexpr double grade = 0.06;   // slope that doubles the cost of a step
constexpr double brook = 1.2, per_metre = 0.3, ford_cost = 1.5;
constexpr double stronghold_danger[2] = {110, 5}; // reach in chunks, cost factor next to it
constexpr double barbarian_danger[2] = {240, 10};
constexpr double shore = 1.6, flooded = 40, reuse = 0.4;
constexpr int fade = 3;          // cells left out at the road end of a bandit trail
constexpr double wander = 0.35, wander_scale = 40;
}

struct ShortcutRule {
    size_t near;
    double reach, detour;
};
constexpr ShortcutRule TOWN_SHORTCUT{4, 1500, 1.7};
constexpr ShortcutRule VILLAGE_SHORTCUT{3, 420, 2.2};

namespace ROUTE {
constexpr double smooth = 10;
constexpr double bend[4] = {0, 8, 6, 3};
constexpr double bend_scale = 50;
constexpr double pull[2] = {0.08, 0.01}, pull_max = 4;
constexpr int reach = 48;
constexpr double grade = 0.22, wet = 2, shore = 0.6, eager = 1.5, town = 30;
constexpr int node = 6;
}

// Cost per chunk of water by road kind, indexed by RoadWater then RoadKind.
constexpr double WATER_COST[7][4] = {
    {0, 0, 0, 0},
    {0, 3, 3, 4},
    {0, 24, 30, 14},
    {0, 1, 1, 8},
    {0, 60, 60, 60},
    {0, 14, 14, 14},
    {0, 45, 45, 45},
};

double ground_cost(Type t) {
    switch (t) {
        case Type::BARE_ROCK: return 1.8;
        case Type::SNOWFIELD: return 2.5;
        case Type::BOG: return 2.2;
        case Type::DUNES: return 2;
        case Type::DESERT: return 1.2;
        case Type::JUNGLE: return 1.4;
        case Type::BAMBOO_FOREST: return 1.5;
        case Type::TUNDRA: return 1.2;
        case Type::FOREST: return 1.1;
        case Type::MIXED_FOREST: return 1.1;
        case Type::CONIFER_FOREST: return 1.15;
        case Type::DRY_FOREST: return 1.1;
        default: return 1;
    }
}

Type road_type(RoadKind kind) {
    switch (kind) {
        case RoadKind::TRAIL: return Type::TRAIL;
        case RoadKind::DIRT: return Type::DIRT_ROAD;
        case RoadKind::STONE: return Type::STONE_ROAD;
        default: return Type::NONE;
    }
}

int draw_rank(Type t) {
    switch (t) {
        case Type::FORD: return 1;
        case Type::TRAIL: return 2;
        case Type::DIRT_ROAD: return 3;
        case Type::STONE_ROAD: return 4;
        case Type::BRIDGE: return 5;
        default: return 0;
    }
}

}

// The coarse grid the roads are planned on. Directions d and d ^ 4 are opposite.
struct RoadNetwork::Network {
    int w = 0, n = 0;
    std::array<int, 8> dir{};
    std::vector<uint8_t> open, links, on_road;
    std::vector<float> ground, river;
    const std::vector<float>* elev = nullptr;
    double per_grade = 0;

    static double len(int d) { return d % 2 ? SQRT2 : 1; }
    bool usable(int j) const { return j >= 0 && j < n && open[j]; }

    int direction(int a, int b) const {
        for (int d = 0; d < 8; d++) {
            if (dir[d] == b - a) return d;
        }
        return -1;
    }

    double step(int i, int d) const {
        const int j = i + dir[d];
        const double l = len(d), g = ((*elev)[j] - (*elev)[i]) * per_grade / l;
        // A diagonal step between two river cells crosses the river too.
        const double corner = d % 2 ? std::min(river[i + dir[d - 1]], river[i + dir[(d + 1) % 8]]) : 0;
        return l * (1 + g * g) * (ground[i] + ground[j]) / 2 + std::max<double>(river[j], river[i] ? 0 : corner);
    }

    void lay(const std::vector<int>& path, RoadKind kind) {
        const uint8_t k = static_cast<uint8_t>(kind);
        for (size_t s = 0; s + 1 < path.size(); s++) {
            const int a = path[s], b = path[s + 1], d = direction(a, b);
            links[a * 8 + d] = std::max(links[a * 8 + d], k);
            links[b * 8 + (d ^ 4)] = std::max(links[b * 8 + (d ^ 4)], k);
        }
        for (int i : path) on_road[i] = 1;
    }

    // Joins every node cell to the network, cheapest first. One search spreads from the whole
    // network at once; each node it reaches becomes road and the search goes on from there too.
    // trim(i): cells to leave out at the road end.
    template <typename Trim>
    void grow(const std::vector<int>& nodes, RoadKind kind, Trim trim) {
        std::vector<double> cost(n, INF);
        std::vector<int8_t> from(n, -1);
        std::vector<uint8_t> settled(n, 0);
        std::unordered_set<int> waiting;
        for (int i : nodes) {
            if (!on_road[i]) waiting.insert(i);
        }
        MinHeap<int> heap;
        auto start = [&](int i) {
            cost[i] = 0;
            from[i] = -1;
            settled[i] = 0;
            heap.push(0, i);
        };
        for (int i = 0; i < n; i++) {
            if (on_road[i]) start(i);
        }
        while (!heap.empty() && !waiting.empty()) {
            const int i = heap.pop();
            if (settled[i]) continue;
            settled[i] = 1;
            if (waiting.erase(i)) {
                std::vector<int> path{i};
                while (from[path.back()] >= 0) path.push_back(path.back() - dir[from[path.back()]]);
                const size_t cut = trim(i);
                if (cut && path.size() > cut * 2 + 1) {
                    lay(std::vector<int>(path.begin(), path.end() - cut), kind);
                } else {
                    lay(path, kind);
                }
                for (int p : path) {
                    if (on_road[p]) start(p);
                }
                settled[i] = 1;
            }
            for (int d = 0; d < 8; d++) {
                const int j = i + dir[d];
                if (!usable(j)) continue;
                const double c = cost[i] + step(i, d);
                if (c < cost[j] - 1e-9) {
                    cost[j] = c;
                    from[j] = static_cast<int8_t>(d);
                    settled[j] = 0;
                    heap.push(c, j);
                }
            }
        }
    }
};

RoadNetwork::RoadNetwork(uint32_t p_seed, const Hydrology& p_hydrology, const Rivers& p_rivers, Ground& p_ground,
        const std::vector<Site>& p_sites, const std::vector<Type>& p_cell_biomes) :
        seed(p_seed),
        hydrology(p_hydrology),
        ground(p_ground),
        sites(p_sites) {
    plan(p_rivers, p_cell_biomes);
    for (const Site& p : sites) {
        site_cells.insert(p.cell);
        if (p.type == SiteType::CITY || p.type == SiteType::TOWN) towns.push_back(&p);
    }
}

void RoadNetwork::plan(const Rivers& p_rivers, const std::vector<Type>& p_cell_biomes) {
    const Hydrology& h = hydrology;
    const int W = h.w, H = h.h, n = W * H, C = Hydrology::CELL;
    Network net;
    net.w = W;
    net.n = n;
    net.dir = {1, W + 1, W, W - 1, -1, -W - 1, -W, -W + 1};
    net.open.assign(n, 0);
    for (int i = 0; i < n; i++) net.open[i] = h.in_zone[i] && !h.sea[i] && h.lake_id[i] < 0;
    net.links.assign(static_cast<size_t>(n) * 8, 0);
    net.on_road.assign(n, 0);
    net.elev = &h.elev;
    net.per_grade = METERS_PER_UNIT / (C * CHUNK_M) / ROADS::grade;

    // Share of a cell that is really sea or lake chunk by chunk; the coarse grid can take a narrow
    // strait for land. Only cells beside water are worth checking.
    auto flooded_share = [&](int i) {
        const int cx = i % W, cy = i / W;
        bool near = false;
        for (int b = -1; b <= 1 && !near; b++) {
            for (int a = -1; a <= 1 && !near; a++) {
                const int x = cx + a, y = cy + b;
                near = x >= 0 && y >= 0 && x < W && y < H && (h.sea[y * W + x] || h.lake_id[y * W + x] >= 0);
            }
        }
        if (!near) return 0.0;
        constexpr int SAMPLES[5][2] = {{0, 0}, {-5, -5}, {5, -5}, {-5, 5}, {5, 5}};
        int wet = 0;
        for (const auto& s : SAMPLES) {
            const int x = round_int(h.cell_x(i) + s[0]), y = round_int(h.cell_y(i) + s[1]);
            if (h.water_at(x, y, ground.raw_height(x, y)) != Water::NONE) wet++;
        }
        return wet / 5.0;
    };

    const std::vector<uint8_t>& is_river = p_rivers.river_cells();
    net.ground.assign(n, 0);
    net.river.assign(n, 0);
    for (int i = 0; i < n; i++) {
        if (!net.open[i]) continue;
        bool shore = false;
        for (int d : net.dir) shore = shore || !net.usable(i + d);
        net.ground[i] = static_cast<float>(ground_cost(p_cell_biomes[i]) * (shore ? ROADS::shore : 1) + ROADS::flooded * flooded_share(i));
        if (is_river[i]) net.river[i] = static_cast<float>(ROADS::brook + ROADS::per_metre * river_width_m(h.acc[i] * Hydrology::CELL_KM2));
    }
    for (const auto& [fx, fy] : p_rivers.fords()) {
        const int x = static_cast<int>(std::floor((fx - h.x0) / C)), y = static_cast<int>(std::floor((fy - h.y0) / C));
        if (x >= 0 && y >= 0 && x < W && y < H && net.river[y * W + x]) net.river[y * W + x] = static_cast<float>(ROADS::ford_cost);
    }
    for (const Site& p : sites) {
        const double* danger = p.type == SiteType::STRONGHOLD ? ROADS::stronghold_danger
            : p.type == SiteType::BARBARIAN                    ? ROADS::barbarian_danger
                                                                : nullptr;
        if (!danger) continue;
        const int r = static_cast<int>(std::ceil(danger[0] / C)), cx = p.cell % W, cy = p.cell / W;
        for (int b = -r; b <= r; b++) {
            for (int a = -r; a <= r; a++) {
                const int x = cx + a, y = cy + b;
                const double near = 1 - std::hypot(a, b) * C / danger[0];
                if (x >= 0 && y >= 0 && x < W && y < H && near > 0) net.ground[y * W + x] *= static_cast<float>(1 + (danger[1] - 1) * near);
            }
        }
    }

    std::vector<const Site*> civil;
    for (const Site& p : sites) {
        if (p.type == SiteType::CITY || p.type == SiteType::TOWN || p.type == SiteType::VILLAGE) civil.push_back(&p);
    }
    auto is_stone = [](const Site* p) {
        return p->type == SiteType::CITY || (p->type == SiteType::TOWN && p->radius >= ROADS::stone_town);
    };
    auto cells_of = [](const std::vector<const Site*>& list, auto keep) {
        std::vector<int> out;
        for (const Site* p : list) {
            if (keep(p)) out.push_back(p->cell);
        }
        return out;
    };
    // The biggest place of a landmass starts its network.
    auto begin = [&](std::vector<const Site*> list) {
        std::unordered_set<int> started;
        for (const Site& p : sites) {
            if (net.on_road[p.cell]) started.insert(p.landmass);
        }
        std::stable_sort(list.begin(), list.end(), [](const Site* a, const Site* b) { return a->radius > b->radius; });
        for (const Site* p : list) {
            if (started.insert(p->landmass).second) net.on_road[p->cell] = 1;
        }
    };
    auto none = [](int) { return size_t(0); };

    std::vector<const Site*> cities;
    std::unordered_set<int> stone_land;
    for (const Site* p : civil) {
        if (p->type != SiteType::CITY) continue;
        cities.push_back(p);
        stone_land.insert(p->landmass);
    }
    begin(cities);
    net.grow(cells_of(civil, [&](const Site* p) { return is_stone(p) && stone_land.count(p->landmass); }), RoadKind::STONE, none);
    begin(civil);
    net.grow(cells_of(civil, [](const Site* p) { return p->type == SiteType::TOWN; }), RoadKind::DIRT, none);
    net.grow(cells_of(civil, [](const Site*) { return true; }), RoadKind::DIRT, none);
    add_shortcuts(net, civil, is_stone);

    std::unordered_set<int> bandits;
    std::vector<int> wild;
    for (const Site& p : sites) {
        if (p.type == SiteType::STRONGHOLD) bandits.insert(p.cell);
        if (p.type == SiteType::STRONGHOLD || p.type == SiteType::BARBARIAN) wild.push_back(p.cell);
    }
    net.grow(wild, RoadKind::TRAIL, [&](int i) { return size_t(bandits.count(i) ? ROADS::fade : 0); });
    trace(net.links);
}

// Direct links between neighbours that are close, but a long way apart by road.
void RoadNetwork::add_shortcuts(Network& net, const std::vector<const Site*>& p_civil, const std::function<bool(const Site*)>& p_stone) {
    const int W = net.w, n = net.n;
    const double C = Hydrology::CELL;
    auto apart = [W](int i, int j) { return std::hypot(i % W - j % W, i / W - j / W); };
    struct Way {
        double cost;
        std::vector<int> path;
    };
    // Cheapest way from a to b: over roads only (by length), or over open land (roads are cheap).
    auto search = [&](int a, int b, double limit, bool roads_only) -> std::optional<Way> {
        std::unordered_map<int, double> best{{a, 0}};
        std::unordered_map<int, int> from;
        std::unordered_set<int> done;
        MinHeap<int> heap;
        const double low = roads_only ? 1 : ROADS::reuse;
        heap.push(low * apart(a, b), a);
        while (!heap.empty()) {
            const int i = heap.pop();
            if (!done.insert(i).second) continue;
            if (i == b) {
                std::vector<int> path{b};
                for (auto it = from.find(b); it != from.end(); it = from.find(path.back())) path.push_back(it->second);
                return Way{best[b], path};
            }
            for (int d = 0; d < 8; d++) {
                const int j = i + net.dir[d];
                const uint8_t road = net.links[i * 8 + d];
                if (roads_only ? !road : !net.usable(j)) continue;
                const double c = best[i] + (roads_only ? Network::len(d) : road ? net.step(i, d) * ROADS::reuse : net.step(i, d));
                const double f = c + low * apart(j, b);
                auto known = best.find(j);
                if (f <= limit && c < (known != best.end() ? known->second : INF) - 1e-9) {
                    best[j] = c;
                    from[j] = i;
                    done.erase(j);
                    heap.push(f, j);
                }
            }
        }
        return std::nullopt;
    };

    struct Pair {
        const Site *a, *b;
        double d, detour;
    };
    std::vector<Pair> pairs;
    std::unordered_set<int64_t> seen;
    auto collect = [&](const std::vector<const Site*>& list, const ShortcutRule& rule) {
        for (const Site* p : list) {
            std::vector<std::pair<const Site*, double>> near;
            for (const Site* q : list) {
                if (q == p || q->landmass != p->landmass) continue;
                const double d = std::hypot(q->x - p->x, q->y - p->y);
                if (d < rule.reach) near.emplace_back(q, d);
            }
            std::stable_sort(near.begin(), near.end(), [](const auto& u, const auto& v) { return u.second < v.second; });
            if (near.size() > rule.near) near.resize(rule.near);
            for (const auto& [q, d] : near) {
                const int64_t key = int64_t(std::min(p->cell, q->cell)) * n + std::max(p->cell, q->cell);
                if (seen.insert(key).second) pairs.push_back({p, q, d / C, rule.detour});
            }
        }
    };
    std::vector<const Site*> big;
    for (const Site* p : p_civil) {
        if (p->type != SiteType::VILLAGE) big.push_back(p);
    }
    collect(big, TOWN_SHORTCUT);
    collect(p_civil, VILLAGE_SHORTCUT);
    std::stable_sort(pairs.begin(), pairs.end(), [](const Pair& p, const Pair& q) {
        return p.d != q.d ? p.d < q.d : p.a->cell < q.a->cell;
    });
    for (const Pair& pair : pairs) {
        const int a = pair.a->cell, b = pair.b->cell;
        if (search(a, b, pair.d * pair.detour, true)) continue; // close enough by road already
        const std::optional<Way> way = search(a, b, pair.d * pair.detour * 2.5, false);
        if (!way) continue;
        double length = 0;
        for (size_t k = 1; k < way->path.size(); k++) length += apart(way->path[k], way->path[k - 1]);
        if (search(a, b, length * pair.detour, true)) continue;
        net.lay(way->path, p_stone(pair.a) && p_stone(pair.b) ? RoadKind::STONE : RoadKind::DIRT);
    }
}

// Cuts the network into roads, each from one junction, settlement, dead end or change of kind to
// the next, as smooth lines. Roads that meet in a cell share its point.
void RoadNetwork::trace(const std::vector<uint8_t>& p_links) {
    const Hydrology& h = hydrology;
    const int W = h.w, n = static_cast<int>(p_links.size() / 8);
    const std::array<int, 8> dir{1, W + 1, W, W - 1, -1, -W - 1, -W, -W + 1};
    std::unordered_map<int, const Site*> site_at;
    for (const Site& p : sites) site_at[p.cell] = &p;
    std::vector<uint8_t> seen(p_links.size(), 0);
    const double stray = ROADS::wander * Hydrology::CELL * 2;

    auto point = [&](int i) -> std::array<double, 2> {
        if (auto it = site_at.find(i); it != site_at.end()) return {it->second->x + 0.5, it->second->y + 0.5};
        const double x = h.cell_x(i), y = h.cell_y(i);
        return {x + stray * fbm(seed, x, y, ROADS::wander_scale, 2, 151),
            y + stray * fbm(seed, x + 3700, y - 5100, ROADS::wander_scale, 2, 152)};
    };
    auto ways = [&](int i) {
        std::vector<int> out;
        for (int d = 0; d < 8; d++) {
            if (p_links[i * 8 + d]) out.push_back(d);
        }
        return out;
    };
    auto is_end = [&](int i, const std::vector<int>& w) {
        return w.size() != 2 || site_at.count(i) || p_links[i * 8 + w[0]] != p_links[i * 8 + w[1]];
    };
    auto follow = [&](int i, int d) {
        Road road;
        road.kind = static_cast<RoadKind>(p_links[i * 8 + d]);
        road.cells.push_back(i);
        for (;;) {
            seen[i * 8 + d] = 1;
            const int j = i + dir[d];
            seen[j * 8 + (d ^ 4)] = 1;
            road.cells.push_back(j);
            const std::vector<int> w = ways(j);
            if (is_end(j, w) || j == road.cells[0]) break;
            d = w[0] == (d ^ 4) ? w[1] : w[0];
            i = j;
        }
        std::vector<std::array<double, 2>> pts;
        for (int c : road.cells) pts.push_back(point(c));
        for (int t = 0; t < 2; t++) {
            std::vector<std::array<double, 2>> next = pts;
            for (size_t k = 1; k + 1 < pts.size(); k++) {
                for (int c = 0; c < 2; c++) next[k][c] = 0.25 * pts[k - 1][c] + 0.5 * pts[k][c] + 0.25 * pts[k + 1][c];
            }
            pts = std::move(next);
        }
        road.pts = chaikin(chaikin(pts));
        road.box = {INF, INF, -INF, -INF};
        for (const auto& [x, y] : road.pts) {
            road.box = {std::min(road.box[0], x), std::min(road.box[1], y), std::max(road.box[2], x), std::max(road.box[3], y)};
        }
        list.push_back(std::move(road));
    };
    for (int i = 0; i < n; i++) {
        const std::vector<int> w = ways(i);
        if (w.empty() || !is_end(i, w)) continue;
        for (int d : w) {
            if (!seen[i * 8 + d]) follow(i, d);
        }
    }
    for (int i = 0; i < n; i++) { // closed rings
        for (int d : ways(i)) {
            if (!seen[i * 8 + d]) follow(i, d);
        }
    }
}

// The chunk where the roads of a planned junction meet: near the plan, dry and level.
// Settlements keep their own chunk.
std::array<int, 2> RoadNetwork::node(int p_cell, double px, double py, bool p_site) {
    if (auto it = nodes.find(p_cell); it != nodes.end()) return it->second;
    const int X = static_cast<int>(std::floor(px)), Y = static_cast<int>(std::floor(py));
    std::array<int, 2> best{X, Y};
    if (!p_site) {
        double least = INF;
        for (int dy = -ROUTE::node; dy <= ROUTE::node; dy += 2) {
            for (int dx = -ROUTE::node; dx <= ROUTE::node; dx += 2) {
                const RoadGround a = ground.road(X + dx, Y + dy);
                const double slope = std::abs(ground.road(X + dx + 1, Y + dy).e - a.e) + std::abs(ground.road(X + dx, Y + dy + 1).e - a.e);
                const double cost = (a.water != RoadWater::NONE ? 10 : 0) + a.wet + slope * 200 + 0.1 * std::hypot(dx, dy);
                if (cost < least) {
                    least = cost;
                    best = {X + dx, Y + dy};
                }
            }
        }
    }
    nodes.emplace(p_cell, best);
    return best;
}

// Rounds off the coarse grid's corners and gives the line gentle bends. Both ends stay put.
std::vector<std::array<double, 2>> RoadNetwork::bend(std::vector<std::array<double, 2>> line, RoadKind kind) const {
    const int n = static_cast<int>(line.size()), win = static_cast<int>(ROUTE::smooth / RIVER::step);
    for (int t = 0; t < 2; t++) {
        std::vector<double> X{0}, Y{0};
        for (const auto& [x, y] : line) {
            X.push_back(X.back() + x);
            Y.push_back(Y.back() + y);
        }
        for (int k = 0; k < n; k++) {
            const int w = std::min({win, k, n - 1 - k});
            line[k] = {(X[k + w + 1] - X[k - w]) / (2 * w + 1), (Y[k + w + 1] - Y[k - w]) / (2 * w + 1)};
        }
    }
    const double amp = ROUTE::bend[static_cast<int>(kind)] / 0.5;
    for (int k = 0; k < n; k++) {
        const double a = amp * smooth_range(0, 40, std::min(k, n - 1 - k) * RIVER::step);
        const double x = line[k][0], y = line[k][1];
        line[k] = {x + a * fbm(seed, x, y, ROUTE::bend_scale, 2, 153), y + a * fbm(seed, x + 3700, y - 5100, ROUTE::bend_scale, 2, 154)};
    }
    return resample(line);
}

// The cheapest chunks from start to goal near the line (A*), each sharing a side with the next,
// so nobody has to step diagonally to stay on the road.
std::vector<RoadNetwork::Step> RoadNetwork::cheapest(const std::vector<std::array<double, 2>>& line, RoadKind kind,
        std::array<int, 2> p_start, std::array<int, 2> p_goal, const std::function<bool(int, int)>& p_in_town) {
    constexpr int B = 8;
    struct Node {
        int x, y;
        double best = INF, left = 0, cost = INF, e = 0, wet = 0;
        RoadWater water = RoadWater::NONE;
        Node *from = nullptr, *corner = nullptr;
        bool done = false;
    };
    std::unordered_map<int64_t, std::vector<int>> near;
    for (int k = 0; k < static_cast<int>(line.size()); k += 2) {
        near[pack_xy(static_cast<int>(std::floor(line[k][0] / B)), static_cast<int>(std::floor(line[k][1] / B)))].push_back(k);
    }
    const int reach = (ROUTE::reach + B - 1) / B, k_kind = static_cast<int>(kind);
    std::unordered_map<int64_t, Node> nodes_at;
    auto at = [&](int x, int y) -> Node& {
        auto [it, added] = nodes_at.try_emplace(pack_xy(x, y));
        Node& q = it->second;
        if (!added) return q;
        q.x = x;
        q.y = y;
        // The nearest point of the planned line: how far off, and how much of the way is left.
        double d = INF;
        int s = 0;
        const int bx = static_cast<int>(std::floor(x / double(B))), by = static_cast<int>(std::floor(y / double(B)));
        for (int r = 0; r <= reach && d > double((r - 1) * B) * ((r - 1) * B); r++) {
            for (int b = -r; b <= r; b++) {
                const int stride = std::abs(b) == r || r == 0 ? 1 : 2 * r;
                for (int a = -r; a <= r; a += stride) {
                    auto bucket = near.find(pack_xy(bx + a, by + b));
                    if (bucket == near.end()) continue;
                    for (int k : bucket->second) {
                        const double e = std::pow(line[k][0] - x - 0.5, 2) + std::pow(line[k][1] - y - 0.5, 2);
                        if (e < d) {
                            d = e;
                            s = k;
                        }
                    }
                }
            }
        }
        q.left = (line.size() - 1 - s) * RIVER::step;
        if (d <= double(ROUTE::reach) * ROUTE::reach) {
            const RoadGround g = ground.road(x, y);
            q.e = g.e;
            q.wet = g.wet;
            q.water = g.water;
            q.cost = 1 + std::min(ROUTE::pull_max, ROUTE::pull[0] * std::sqrt(d) + ROUTE::pull[1] * d) +
                (q.water != RoadWater::NONE ? WATER_COST[static_cast<int>(q.water)][k_kind] : ROUTE::wet * q.wet + (q.e < 0.002 ? ROUTE::shore : 0)) +
                (p_in_town(x, y) ? ROUTE::town : 0);
        }
        return q;
    };

    Node& first = at(p_start[0], p_start[1]);
    Node* last = &at(p_goal[0], p_goal[1]);
    first.best = 0;
    MinHeap<Node*> heap;
    heap.push(0, &first);
    while (!heap.empty()) {
        Node* q = heap.pop();
        if (q->done) continue;
        q->done = true;
        if (q == last) break;
        for (int dy = -1; dy <= 1; dy++) {
            for (int dx = -1; dx <= 1; dx++) {
                if (!dx && !dy) continue;
                Node& p = at(q->x + dx, q->y + dy);
                if (p.done || p.cost == INF) continue;
                const double len = dx && dy ? SQRT2 : 1, grade = (p.e - q->e) * METERS_PER_UNIT / CHUNK_M / len / ROUTE::grade;
                double c = len * ((p.cost + q->cost) / 2 + std::min(12.0, grade * grade));
                Node* corner = nullptr;
                if (dx && dy) {
                    Node& a = at(q->x + dx, q->y);
                    Node& b = at(q->x, q->y + dy);
                    corner = b.cost < a.cost ? &b : &a;
                    if (corner->cost == INF) continue;
                    if (corner->water != RoadWater::NONE) c += corner->cost;
                }
                if (q->best + c < p.best - 1e-9) {
                    p.best = q->best + c;
                    p.from = q;
                    p.corner = corner;
                    heap.push(p.best + ROUTE::eager * p.left, &p);
                }
            }
        }
    }
    std::vector<Step> path;
    for (Node* q = last; q; q = q->from) {
        path.push_back({q->x, q->y, RoadWater::NONE});
        if (q->from && q->corner) path.push_back({q->corner->x, q->corner->y, RoadWater::NONE});
    }
    for (Step& s : path) s.water = ground.road(s.x, s.y, true).water;
    std::reverse(path.begin(), path.end());
    return path;
}

// The chunks of one road. Cities and towns are entered by their gates: a line that ends inside
// one is cut at its edge and led to the nearest gate.
const std::vector<RoadNetwork::Tile>& RoadNetwork::route(size_t p_road, Towns& r_towns) {
    if (auto it = routes.find(p_road); it != routes.end()) return it->second;
    const Road& road = list[p_road];
    std::vector<const TownPlan*> near;
    for (const Site* p : towns) {
        if (p->x > road.box[0] - 99 && p->x < road.box[2] + 99 && p->y > road.box[1] - 99 && p->y < road.box[3] + 99) {
            near.push_back(&r_towns.plan(*p));
        }
    }
    std::vector<Tile>& out = routes[p_road];
    std::vector<std::array<double, 2>> line = resample(road.pts);
    std::array<std::array<int, 2>, 2> ends{};
    for (int k = 0; k < 2; k++) {
        if (k) std::reverse(line.begin(), line.end());
        if (line.empty()) return out;
        const int cell = k ? road.cells.back() : road.cells.front();
        const TownPlan* town = nullptr;
        for (const TownPlan* p : near) {
            if (p->outside(line[0][0], line[0][1]) < 3) {
                town = p;
                break;
            }
        }
        if (town) {
            auto leaves = std::find_if(line.begin(), line.end(), [&](const auto& q) { return town->outside(q[0], q[1]) >= 3; });
            if (leaves == line.end()) return out; // the streets do it all
            line.erase(line.begin(), leaves);
            const TownEnd* gate = &town->ends[0];
            auto far = [&](const TownEnd& q) { return std::hypot(q.x - line[0][0], q.y - line[0][1]); };
            for (const TownEnd& q : town->ends) {
                if (far(q) < far(*gate)) gate = &q;
            }
            ends[k] = {gate->x, gate->y};
        } else {
            ends[k] = node(cell, line[0][0], line[0][1], site_cells.count(cell) > 0);
            line.erase(line.begin());
        }
        line.insert(line.begin(), {ends[k][0] + 0.5, ends[k][1] + 0.5});
    }
    std::reverse(line.begin(), line.end());
    line = bend(resample(line), road.kind);
    auto in_town = [&](int x, int y) {
        for (const TownPlan* p : near) {
            if (p->outside(x, y) < 0.5) return true;
        }
        return false;
    };
    std::vector<Step> path = cheapest(line, road.kind, ends[0], ends[1], in_town);

    // Sharp turns leave dead-end chunks: wherever the path comes back to a chunk, the loop goes.
    std::vector<Step> kept;
    std::unordered_set<int64_t> on_path;
    for (const Step& q : path) {
        const int64_t key = pack_xy(q.x, q.y);
        if (on_path.count(key)) {
            while (kept.back().x != q.x || kept.back().y != q.y) {
                on_path.erase(pack_xy(kept.back().x, kept.back().y));
                kept.pop_back();
            }
        } else {
            on_path.insert(key);
            kept.push_back(q);
        }
    }
    // Each stretch of water is one crossing. Stone roads always bridge it, dirt roads only wide or
    // still water without a ford; everything else is waded.
    const Type own = road_type(road.kind);
    for (size_t a = 0; a < kept.size();) {
        if (kept[a].water == RoadWater::NONE) {
            out.push_back({kept[a].x, kept[a].y, own});
            a++;
            continue;
        }
        size_t b = a;
        bool has[7] = {};
        for (; b < kept.size() && kept[b].water != RoadWater::NONE; b++) has[static_cast<int>(kept[b].water)] = true;
        const bool bridge = road.kind == RoadKind::STONE ||
            (road.kind == RoadKind::DIRT && (has[int(RoadWater::SEA)] || has[int(RoadWater::OXBOW)] || has[int(RoadWater::WATERFALL)] ||
                                                (has[int(RoadWater::WIDE)] && !has[int(RoadWater::FORD)])));
        for (; a < b; a++) out.push_back({kept[a].x, kept[a].y, bridge ? Type::BRIDGE : Type::FORD});
    }
    return out;
}

void RoadNetwork::draw(Grid& g, int ox, int oy, Towns& r_towns) {
    const int M = ROUTE::reach, S = g.size;
    std::vector<uint8_t> drawn(static_cast<size_t>(S) * S, 0);
    for (size_t r = 0; r < list.size(); r++) {
        const std::array<double, 4>& b = list[r].box;
        if (b[2] < ox - M || b[3] < oy - M || b[0] > ox + S + M || b[1] > oy + S + M) continue;
        for (const Tile& t : route(r, r_towns)) {
            const int X = t.x - ox, Y = t.y - oy;
            if (!g.inside(X, Y)) continue;
            const int i = Y * S + X, rank = draw_rank(t.type);
            if (rank > drawn[i]) {
                drawn[i] = static_cast<uint8_t>(rank);
                g.c[i] = t.type;
            }
        }
    }
}

}

#include "world/overmap/overmap_towns.h"

#include "world/overmap/overmap_biomes.h"
#include "world/overmap/overmap_grid.h"
#include "world/overmap/overmap_ground.h"
#include "world/overmap/overmap_hydrology.h"
#include "world/overmap/overmap_roads.h"
#include "world/overmap/overmap_sites.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>

namespace overmap {

namespace {

namespace TOWN_PLAN {
constexpr int walled_city = 32;    // cities of at least this radius have a walled old town inside
constexpr int walled_town = 14;    // towns of at least this radius have a wall around them
constexpr double old_town = 0.5;   // radius of the old town's wall, as a share of the city's
constexpr double min_gate_angle = 0.5; // roads arriving closer together than this share a gate
constexpr double min_gap = 0.9;    // no extra gate where two gates are closer than twice this
constexpr double shore_gap = 2;    // chunks kept free between the edge and the sea or a lake
constexpr int rays = 72;
}

namespace CAMPS {
constexpr double castle[2] = {0.12, 0.45}; // share of strongholds in a ruined castle: on low ground, on hills
constexpr double hills[2] = {0.2, 0.45};   // elevation where the second share starts to count, and counts fully
constexpr double woods = 0.8;              // share of forest around a stronghold that makes it a hideout
constexpr double behind_river = 0.3;       // a river farther off than this (x radius) bounds the place
}

double camp_wobble(CampStyle s) {
    switch (s) {
        case CampStyle::HIDEOUT: return 0.18;
        case CampStyle::NORTH: return 0.08;
        case CampStyle::DRY: return 0.1;
        case CampStyle::JUNGLE: return 0.15;
        default: return 0.12;
    }
}

namespace VILLAGE {
constexpr double lanes_per = 3, lane_length[2] = {0.7, 1.3}, built = 0.75;
constexpr int barn_every = 5, church_from = 6, tavern_from = 5;
}

struct LotRule {
    Type type;
    double weight;
    bool zoned;
    double zone[2]; // share of the farthest lot's distance from the middle
    int min, max;
    bool main_street;
    double gate_clearance;
};

constexpr LotRule LOT_RULES[] = {
    {Type::BUILDING, 40, false, {0, 0}, 0, 0, false, 0},
    {Type::FOOD_MARKET, 0.6, false, {0, 0}, 0, 0, false, 0},
    {Type::EQUIPMENT_MARKET, 0.4, false, {0, 0}, 0, 0, false, 0},
    {Type::MARKET_HALL, 0.3, false, {0, 0}, 0, 0, false, 0},
    {Type::SMITHY, 0.2, false, {0, 0}, 0, 0, false, 0},
    {Type::PARK, 35, true, {0.15, 0.85}, 1, 4, false, 0},
    {Type::TAVERN, 5, true, {0, 0.45}, 1, 3, true, 6},
    {Type::ADVENTURER_GUILD, 3, true, {0, 0.45}, 1, 1, true, 6},
    {Type::CHURCH, 1, true, {0, 0.45}, 1, 1, true, 6},
    {Type::GRAVEYARD, 0.375, false, {0, 0}, 0, 0, false, 0},
};

// How a settlement's own grid marks the water under it.
constexpr Type STILL_WATER = Type::OCEAN;
constexpr Type RUNNING_WATER = Type::RIVER;

constexpr int SIDES[4][2] = {{0, 1}, {0, -1}, {1, 0}, {-1, 0}};

double wrap_angle(double a) {
    return std::fmod(std::fmod(a, TAU) + TAU, TAU);
}

bool is_country_road(Type t) {
    return t == Type::DIRT_ROAD || t == Type::STONE_ROAD || t == Type::TRAIL;
}

// Draws a street or wall chunk, as the `ok` of Grid::line, so always false. Streets bridge rivers,
// walls stop at them, and nothing goes over still water.
std::function<bool(int, int)> street_into(Grid& g, Type tile) {
    return [&g, tile](int x, int y) {
        const Type here = g.get(x, y);
        if (here == RUNNING_WATER) {
            if (tile != Type::WALL) g.set(x, y, Type::BRIDGE);
        } else if (here != STILL_WATER && here != Type::BRIDGE) {
            g.set(x, y, tile);
        }
        return false;
    };
}

}

Radial::Radial(uint32_t p_seed, double p_base, uint32_t p_salt, int p_count, double p_amp) :
        base(p_base) {
    for (int i = 0; i < p_count; i++) {
        const double a = p_amp * (0.5 + unit(p_seed, p_salt, i)) / (1 + i * 0.7);
        const double phase = unit(p_seed, p_salt, i + 50) * TAU;
        harmonics.push_back({static_cast<double>(i + 2), a, phase});
    }
}

double Radial::operator()(double p_angle) const {
    double r = base;
    for (const auto& [k, a, phase] : harmonics) r *= 1 + a * std::sin(k * p_angle + phase);
    return r;
}

double TownPlan::outer_radius(double a) const {
    const double r = site->radius * wobble(a);
    if (village) return r;
    const int n = static_cast<int>(shore.size());
    const double t = wrap_angle(a) / TAU * n;
    const int k = static_cast<int>(std::floor(t));
    const double f = t - k;
    return std::max(3.0, std::min(r, shore[k % n] * (1 - f) + shore[(k + 1) % n] * f));
}

double TownPlan::wall_radius(double a) const {
    if (!inner) return centre + 0.5;
    return std::min(site->radius * TOWN_PLAN::old_town * wall_wobble(a), outer_radius(a) * 0.65);
}

double TownPlan::outside(double x, double y) const {
    const double d = std::hypot(x - site->x, y - site->y);
    return d > outer_r * 1.5 ? d - outer_r : d - outer_radius(std::atan2(y - site->y, x - site->x));
}

Towns::Towns(uint32_t p_seed, Ground& p_ground, const Hydrology& p_hydrology, const std::vector<Road>& p_roads) :
        seed(p_seed),
        ground(p_ground),
        hydrology(p_hydrology),
        roads(p_roads) {
}

TownPlan& Towns::plan(const Site& p_site) {
    auto [it, added] = plans.try_emplace(&p_site);
    TownPlan& p = it->second;
    if (!added) return p;
    p.site = &p_site;
    p.seed = hash(seed, STREAM_CITY, p_site.cell);
    p.rnd = Sequence{p.seed};
    if (p_site.type == SiteType::VILLAGE) {
        p.village = true;
        p.wobble = Radial(p.seed, 1, 12, 4, 0.2);
        p.outer_r = p_site.radius * 1.2;
    } else if (p_site.type == SiteType::STRONGHOLD || p_site.type == SiteType::BARBARIAN) {
        plan_camp(p);
    } else {
        plan_town(p);
    }
    return p;
}

template <typename Stops>
std::vector<double> Towns::shore_limit(const Site& site, Stops stops) {
    constexpr int N = TOWN_PLAN::rays;
    std::array<double, N> rays;
    for (int k = 0; k < N; k++) {
        const double c = std::cos(k * TAU / N), s = std::sin(k * TAU / N);
        int r = 3;
        while (r < site.radius * 1.5 && !stops(ground.road(round_int(site.x + c * r), round_int(site.y + s * r)).water)) r++;
        rays[k] = r;
    }
    std::vector<double> out(N);
    for (int k = 0; k < N; k++) out[k] = std::min({rays[(k + N - 1) % N], rays[k], rays[(k + 1) % N]}) - TOWN_PLAN::shore_gap;
    return out;
}

// A camp's style comes from its culture, or for bandits from the ground: a ruin on hills now and
// then, a hideout in the woods, else a fort. Seas and lakes bound it, and so do rivers unless one
// runs close to the middle.
void Towns::plan_camp(TownPlan& p) {
    const Site& site = *p.site;
    const int R = site.radius;
    switch (site.culture) {
        case Culture::NORTH: p.style = CampStyle::NORTH; break;
        case Culture::DRY: p.style = CampStyle::DRY; break;
        case Culture::JUNGLE: p.style = CampStyle::JUNGLE; break;
        default: {
            constexpr int N = 16;
            int woods = 0;
            for (int k = 0; k < N; k++) {
                const double a = k * TAU / N, r = R * (k % 2 ? 1.1 : 0.5);
                const int x = round_int(site.x + std::cos(a) * r), y = round_int(site.y + std::sin(a) * r);
                if (is_forest(biome_at(seed, x, y, ground.site(x, y)))) woods++;
            }
            const double hill = smooth_range(CAMPS::hills[0], CAMPS::hills[1], hydrology.cell_elevation(site.cell));
            if (unit(p.seed, 1) < CAMPS::castle[0] + (CAMPS::castle[1] - CAMPS::castle[0]) * hill) {
                p.style = CampStyle::CASTLE;
            } else {
                p.style = static_cast<double>(woods) / N >= CAMPS::woods ? CampStyle::HIDEOUT : CampStyle::FORT;
            }
        }
    }
    auto river = [](RoadWater w) { return w != RoadWater::NONE && w != RoadWater::SEA; };
    const std::vector<double> rivers = shore_limit(site, river);
    const bool bounded = *std::min_element(rivers.begin(), rivers.end()) + TOWN_PLAN::shore_gap >= R * CAMPS::behind_river;
    p.shore = shore_limit(site, [&](RoadWater w) { return w == RoadWater::SEA || (bounded && river(w)); });
    p.wobble = Radial(p.seed, 1, 12, 4, camp_wobble(p.style));
    for (int k = 0; k < TOWN_PLAN::rays; k++) p.outer_r = std::max(p.outer_r, p.outer_radius(k * TAU / TOWN_PLAN::rays));
}

// The outline, a wobbly circle pulled in where the sea or a lake is nearer, and one main street
// for each road that arrives, then more in the widest gaps between them.
void Towns::plan_town(TownPlan& p) {
    const Site& site = *p.site;
    const int R = site.radius;
    const bool city = site.type == SiteType::CITY;
    p.inner = city && R >= TOWN_PLAN::walled_city;
    const double grow = p.inner ? std::min(1.0, (R - TOWN_PLAN::walled_city) / 12.0) : 0;
    p.wobble = Radial(p.seed, 1, 12, 5, 0.14);
    p.wall_wobble = Radial(p.seed, 1, 11, 4, 0.16);

    constexpr int N = TOWN_PLAN::rays;
    p.shore = shore_limit(site, [](RoadWater w) { return w == RoadWater::SEA; });
    p.centre = city ? (p.inner ? 3 : 2) : (R >= 13 ? 2 : 1);
    p.walled = !city && R >= TOWN_PLAN::walled_town;
    p.rings = p.inner ? std::max(1, round_int(grow * 2) + 1) : 0;

    struct Street {
        double a;
        bool road;
    };
    struct Arrival {
        double a;
        RoadKind kind;
    };
    auto apart = [](double a, double b) {
        const double d = std::fmod(std::abs(a - b), TAU);
        return std::min(d, TAU - d);
    };
    std::vector<Arrival> arriving;
    for (const Road& road : roads) {
        for (int end = 0; end < 2; end++) {
            if ((end ? road.cells.back() : road.cells.front()) != site.cell) continue;
            std::vector<std::array<double, 2>> pts = road.pts;
            if (end) std::reverse(pts.begin(), pts.end());
            auto out = std::find_if(pts.begin(), pts.end(), [&](const auto& q) { return std::hypot(q[0] - site.x, q[1] - site.y) >= R; });
            const std::array<double, 2>& q = out != pts.end() ? *out : pts.back();
            arriving.push_back({std::atan2(q[1] - site.y, q[0] - site.x), road.kind});
        }
    }
    std::stable_sort(arriving.begin(), arriving.end(), [](const Arrival& u, const Arrival& v) {
        return u.kind != v.kind ? u.kind > v.kind : u.a < v.a;
    });
    std::vector<Street> streets;
    for (const Arrival& r : arriving) {
        if (std::all_of(streets.begin(), streets.end(), [&](const Street& s) { return apart(s.a, r.a) >= TOWN_PLAN::min_gate_angle; })) {
            streets.push_back({r.a, true});
        }
    }
    const size_t wanted = p.inner ? 5 + round_int(grow * 3) : city ? 6 : 4;
    if (streets.empty()) streets.push_back({p.rnd() * TAU, false});
    auto by_angle = [](const Street& u, const Street& v) { return u.a < v.a; };
    while (streets.size() < wanted) {
        std::stable_sort(streets.begin(), streets.end(), by_angle);
        size_t from = 0;
        double gap = -1;
        for (size_t k = 0; k < streets.size(); k++) {
            const double g = k + 1 < streets.size() ? streets[k + 1].a - streets[k].a : streets[0].a + TAU - streets[k].a;
            if (g > gap) {
                gap = g;
                from = k;
            }
        }
        if (gap < 2 * TOWN_PLAN::min_gap) break;
        streets.push_back({streets[from].a + gap * (0.5 + 0.2 * (p.rnd() - 0.5)), false});
    }
    // A street that would only lead to the shore is left out, unless a road needs it.
    std::vector<Street> kept;
    for (const Street& s : streets) {
        if (s.road || p.outer_radius(s.a) > R * 0.6) kept.push_back(s);
    }
    if (kept.empty()) kept = streets;
    std::stable_sort(kept.begin(), kept.end(), by_angle);

    for (int k = 0; k < N; k++) p.outer_r = std::max(p.outer_r, p.outer_radius(k * TAU / N));
    auto at = [&](double a, double r, bool road) {
        return TownEnd{a, round_int(site.x + std::cos(a) * r), round_int(site.y + std::sin(a) * r), road};
    };
    for (const Street& s : kept) {
        p.ends.push_back(at(s.a, p.outer_radius(s.a), s.road));
        p.gates.push_back(at(s.a, p.wall_radius(s.a), false));
    }
}

// Streets, walls, the middle and the building lots of a city or town.
void layout_town(Grid& g, TownPlan& plan, int ox, int oy) {
    using RadiusAt = std::function<double(double)>;
    const Site& site = *plan.site;
    const int cx = site.x - ox, cy = site.y - oy;
    const bool city = site.type == SiteType::CITY;
    Sequence& rnd = plan.rnd;
    std::vector<TownEnd> gates = plan.gates, ends = plan.ends;
    for (TownEnd& q : gates) {
        q.x -= ox;
        q.y -= oy;
    }
    for (TownEnd& q : ends) {
        q.x -= ox;
        q.y -= oy;
    }
    const size_t count = gates.size();
    const std::function<bool(int, int)> street = street_into(g, Type::ROAD), wall = street_into(g, Type::WALL);
    const RadiusAt wall_radius = [&](double a) { return plan.wall_radius(a); };
    const RadiusAt outer_radius = [&](double a) { return plan.outer_radius(a); };

    // Splits the block between two main streets and two radii by alleys.
    auto subdivide = [&](double a1, double a2, const RadiusAt& inner_at, const RadiusAt& outer_at) {
        const double s = wrap_angle(a1), e = wrap_angle(a2);
        auto ok = [&](int x, int y) {
            const double d = std::hypot(x - cx, y - cy), a = wrap_angle(std::atan2(y - cy, x - cx));
            return d >= inner_at(a) - 0.5 && d <= outer_at(a) + 0.5 && (s >= e ? a >= s || a <= e : a >= s && a <= e) &&
                g.get(x, y) == Type::NONE;
        };
        const double u = a1, v = a2 > a1 ? a2 : a2 + TAU;
        double minx = 1e18, miny = 1e18, maxx = -1e18, maxy = -1e18;
        for (int i = 0; i <= 16; i++) {
            const double a = u + (v - u) * i / 16;
            for (double r : {inner_at(a), outer_at(a)}) {
                const double x = cx + std::cos(a) * r, y = cy + std::sin(a) * r;
                minx = std::min(minx, x);
                maxx = std::max(maxx, x);
                miny = std::min(miny, y);
                maxy = std::max(maxy, y);
            }
        }
        std::function<void(int, int, int, int, int)> split = [&](int x, int y, int w, int h, int depth) {
            if (depth <= 0 || w < 5 || h < 5) return;
            if (w > h) {
                const int m = x + static_cast<int>(std::floor(w * (0.35 + rnd() * 0.3)));
                g.line(m, y, m, y + h, Type::ALLEY, ok);
                split(x, y, m - x, h, depth - 1);
                split(m + 1, y, x + w - m - 1, h, depth - 1);
            } else {
                const int m = y + static_cast<int>(std::floor(h * (0.35 + rnd() * 0.3)));
                g.line(x, m, x + w, m, Type::ALLEY, ok);
                split(x, y, w, m - y, depth - 1);
                split(x, m + 1, w, y + h - m - 1, depth - 1);
            }
        };
        const int x0 = static_cast<int>(std::floor(minx)), y0 = static_cast<int>(std::floor(miny));
        split(x0, y0, static_cast<int>(std::ceil(maxx)) - x0, static_cast<int>(std::ceil(maxy)) - y0, 6);
    };

    for (const TownEnd& q : ends) g.line(cx, cy, q.x, q.y, Type::ROAD, street);
    if (plan.inner) {
        std::vector<double> fracs;
        for (int i = 0; i < plan.rings; i++) fracs.push_back(std::pow((i + 1.0) / plan.rings, 0.8));
        for (int i = 0; i < plan.rings; i++) {
            const double f = fracs[i];
            g.radial(cx, cy, 0, TAU, [&](double a) { return f * plan.wall_radius(a); }, Type::ROAD, i == plan.rings - 1 ? wall : street);
        }
        for (size_t i = 0; i < count; i++) {
            for (size_t j = 0; j < fracs.size(); j++) {
                const double f = fracs[j], prev = j ? fracs[j - 1] : 0;
                const RadiusAt inner_at = j ? RadiusAt([&, prev](double a) { return prev * plan.wall_radius(a); })
                                            : RadiusAt([&](double) { return plan.centre + 4.0; });
                subdivide(gates[i].a, gates[(i + 1) % count].a, inner_at, [&, f](double a) { return f * plan.wall_radius(a); });
            }
        }
    }
    g.radial(cx, cy, 0, TAU, outer_radius, Type::ROAD, plan.walled ? wall : street);
    for (size_t i = 0; i < count; i++) subdivide(ends[i].a, ends[(i + 1) % count].a, wall_radius, outer_radius);
    // Gates: wherever a main street meets a wall.
    for (const TownEnd& q : ends) g.line(cx, cy, q.x, q.y, Type::GATE, [&](int x, int y) { return g.get(x, y) == Type::WALL; });

    // The middle: a palace in cities, a market square in towns, with a street around it.
    const std::function<bool(int, int)> middle = street_into(g, city ? Type::PALACE : Type::PLAZA);
    auto dry = [&](int x, int y) { return g.get(x, y) != RUNNING_WATER && g.get(x, y) != Type::BRIDGE; };
    for (int y = -plan.centre; y <= plan.centre; y++) {
        for (int x = -plan.centre; x <= plan.centre; x++) {
            if (dry(cx + x, cy + y)) middle(cx + x, cy + y);
        }
    }
    if (city) {
        const int edge = plan.centre + 1;
        const int corners[4][2] = {{-edge, -edge}, {edge, -edge}, {edge, edge}, {-edge, edge}};
        for (int i = 0; i < 4; i++) {
            g.line(cx + corners[i][0], cy + corners[i][1], cx + corners[(i + 1) % 4][0], cy + corners[(i + 1) % 4][1], Type::ROAD, street);
        }
    }
    // Some walled cities have a green inside the old town.
    if (plan.inner && rnd() > 0.4) {
        const double a = gates[static_cast<int>(std::floor(rnd() * count))].a, r = plan.wall_radius(a) * 0.55;
        const int mx = round_int(cx + std::cos(a) * r), my = round_int(cy + std::sin(a) * r);
        const double co = std::cos(a), si = std::sin(a);
        const std::function<bool(int, int)> green = street_into(g, Type::PLAINS);
        for (int y = my - 4; y <= my + 4; y++) {
            for (int x = mx - 4; x <= mx + 4; x++) {
                const int dx = x - mx, dy = y - my;
                if (std::hypot(dx, dy) <= 4 && dry(x, y) && g.get(x, y) != Type::PALACE && std::abs(dx * co + dy * si) <= 2.5 &&
                        std::abs(dy * co - dx * si) <= 2.5) {
                    green(x, y);
                }
            }
        }
        const int square[4][2] = {{-2, -2}, {2, -2}, {2, 2}, {-2, 2}};
        std::array<std::array<int, 2>, 4> q;
        for (int i = 0; i < 4; i++) {
            q[i] = {round_int(mx + square[i][0] * co - square[i][1] * si), round_int(my + square[i][0] * si + square[i][1] * co)};
        }
        for (int i = 0; i < 4; i++) g.line(q[i][0], q[i][1], q[(i + 1) % 4][0], q[(i + 1) % 4][1], Type::ROAD, street);
    }

    // Building lots: free chunks beside a street, up to just outside the edge (inside a town's wall).
    auto is_street = [](Type t) {
        return t == Type::ROAD || t == Type::ALLEY || t == Type::WALL || t == Type::GATE || t == Type::PLAZA;
    };
    std::vector<int> lots;
    for (int y = 0; y < g.size; y++) {
        for (int x = 0; x < g.size; x++) {
            if (g.get(x, y) != Type::NONE || plan.outside(x + ox, y + oy) >= (plan.walled ? -0.5 : 1.6)) continue;
            for (const auto& s : SIDES) {
                if (is_street(g.get(x + s[0], y + s[1]))) {
                    lots.push_back(y * g.size + x);
                    break;
                }
            }
        }
    }
    for (int i : lots) g.c[i] = Type::BUILDING;
}

// Gives the building lots their use: nobles in the old town, markets near the gates, then the
// buildings every town needs, then the rest by weight.
void assign_lots(Grid& g, uint32_t p_seed, const TownPlan& plan, int ox, int oy) {
    const Site& site = *plan.site;
    const int cx = site.x - ox, cy = site.y - oy;
    const bool city = site.type == SiteType::CITY;
    struct Gate {
        double a;
        int x, y;
    };
    std::vector<Gate> gates;
    for (const TownEnd& q : plan.inner ? plan.gates : plan.ends) gates.push_back({q.a, q.x - ox, q.y - oy});
    struct Lot {
        int i, x, y;
        double a, d;
        uint32_t h;
        bool main_street, near_main;
        double gate_distance;
    };
    auto is_main = [](Type t) { return t == Type::ROAD || t == Type::GATE || t == Type::PLAZA; };
    std::vector<Lot> lots;
    for (int i = 0; i < static_cast<int>(g.c.size()); i++) {
        if (g.c[i] != Type::BUILDING) continue;
        const int x = i % g.size, y = i / g.size, dx = x - cx, dy = y - cy;
        bool main_street = false, near_main = false;
        for (const auto& s : SIDES) main_street = main_street || is_main(g.get(x + s[0], y + s[1]));
        for (int b = -2; b <= 2 && !near_main; b++) {
            for (int a = -2; a <= 2 && !near_main; a++) near_main = std::abs(a) + std::abs(b) <= 2 && is_main(g.get(x + a, y + b));
        }
        double gate_distance = 1e18;
        for (const Gate& q : gates) gate_distance = std::min(gate_distance, std::hypot(x - q.x, y - q.y));
        lots.push_back({i, x, y, std::atan2(dy, dx), std::hypot(dx, dy), hash(p_seed, x + ox, y + oy, STREAM_LOT), main_street,
            main_street || near_main, gate_distance});
    }
    double far = 1;
    for (const Lot& l : lots) far = std::max(far, l.d);
    auto fits = [&](const Lot& l, const LotRule& t) { return !t.zoned || (l.d >= t.zone[0] * far && l.d <= t.zone[1] * far); };
    std::array<int, static_cast<int>(Type::COUNT)> count{};
    std::vector<uint8_t> used(lots.size(), 0);
    auto take = [&](size_t k, Type t) {
        g.c[lots[k].i] = t;
        used[k] = 1;
        count[static_cast<int>(t)]++;
    };
    auto by_hash = [&](size_t u, size_t v) { return lots[u].h < lots[v].h; };

    if (plan.inner) {
        std::vector<size_t> interior;
        for (size_t k = 0; k < lots.size(); k++) {
            if (lots[k].d < plan.wall_radius(lots[k].a) - 1) interior.push_back(k);
        }
        std::stable_sort(interior.begin(), interior.end(), by_hash);
        const size_t nobles = static_cast<size_t>(std::ceil(interior.size() * 0.6));
        for (size_t k = 0; k < nobles; k++) take(interior[k], Type::NOBLE_HOUSE);
    }

    const int hubs = plan.inner ? 3 : city ? 2 : 1, per_hub = plan.inner ? 13 : city ? 8 : 3;
    const size_t frontage_slots = static_cast<size_t>(std::ceil(per_hub * 0.7));
    constexpr Type MARKET_MIX[5] = {Type::MARKET_HALL, Type::FOOD_MARKET, Type::FOOD_MARKET, Type::EQUIPMENT_MARKET, Type::SMITHY};
    for (int hub = 0; hub < hubs; hub++) {
        const Gate& gate = gates[hub * gates.size() / hubs];
        const double r = plan.wall_radius(gate.a) + (plan.outer_radius(gate.a) - plan.wall_radius(gate.a)) * 0.58;
        const double mx = cx + std::cos(gate.a) * r, my = cy + std::sin(gate.a) * r;
        auto ranked = [&](auto keep, size_t most) {
            std::vector<size_t> pool;
            for (size_t k = 0; k < lots.size(); k++) {
                if (!used[k] && (!plan.inner || lots[k].d >= plan.wall_radius(lots[k].a) - 1) && keep(lots[k])) pool.push_back(k);
            }
            std::stable_sort(pool.begin(), pool.end(), [&](size_t u, size_t v) {
                const double du = std::pow(lots[u].x - mx, 2) + std::pow(lots[u].y - my, 2);
                const double dv = std::pow(lots[v].x - mx, 2) + std::pow(lots[v].y - my, 2);
                return du != dv ? du < dv : lots[u].h < lots[v].h;
            });
            if (pool.size() > most) pool.resize(most);
            return pool;
        };
        const std::vector<size_t> frontage = ranked([](const Lot& l) { return l.main_street; }, frontage_slots);
        const std::vector<size_t> side = ranked([](const Lot& l) { return !l.main_street && l.near_main; }, per_hub - frontage.size());
        for (size_t j = 0; j < frontage.size(); j++) take(frontage[j], MARKET_MIX[j % 5]);
        for (size_t j = 0; j < side.size(); j++) take(side[j], MARKET_MIX[(frontage.size() + j) % 5]);
    }

    auto allowed = [&](const Lot& l, const LotRule& t) {
        return fits(l, t) && (!t.main_street || l.main_street) && (!t.gate_clearance || l.gate_distance >= t.gate_clearance);
    };
    std::vector<size_t> placed;
    for (const LotRule& t : LOT_RULES) {
        while (t.min && count[static_cast<int>(t.type)] < t.min) {
            int best = -1;
            double score = -1;
            for (size_t k = 0; k < lots.size(); k++) {
                if (used[k] || !allowed(lots[k], t)) continue;
                double s = 1e9;
                for (size_t q : placed) s = std::min(s, std::pow(lots[q].x - lots[k].x, 2) + std::pow(lots[q].y - lots[k].y, 2));
                if (s > score || (s == score && lots[k].h > lots[best].h)) {
                    best = static_cast<int>(k);
                    score = s;
                }
            }
            if (best < 0) break;
            take(best, t.type);
            placed.push_back(best);
        }
    }
    std::vector<size_t> order(lots.size());
    for (size_t k = 0; k < order.size(); k++) order[k] = k;
    std::stable_sort(order.begin(), order.end(), by_hash);
    for (size_t k : order) {
        if (used[k]) continue;
        std::vector<const LotRule*> open;
        double total = 0;
        for (const LotRule& t : LOT_RULES) {
            if (!allowed(lots[k], t) || (t.max && count[static_cast<int>(t.type)] >= t.max)) continue;
            open.push_back(&t);
            total += t.weight;
        }
        double roll = std::fmod(static_cast<double>(hash(lots[k].h, STREAM_LOT)), total);
        const LotRule* pick = open.back();
        for (const LotRule* t : open) {
            if ((roll -= t->weight) < 0) {
                pick = t;
                break;
            }
        }
        take(k, pick->type);
    }
}

// No wall and no plan: houses along the roads that lead in and along a few lanes of its own.
void layout_village(Grid& g, TownPlan& plan, int ox, int oy) {
    const Site& site = *plan.site;
    const int R = site.radius, cx = site.x - ox, cy = site.y - oy;
    Sequence& rnd = plan.rnd;
    auto free = [&](int x, int y) { return g.get(x, y) == Type::NONE; };
    if (free(cx, cy)) g.set(cx, cy, Type::DIRT_ROAD);

    // Lanes lead off from a road chunk near the middle, each the way that has most room.
    std::vector<std::array<int, 2>> middle;
    for (int y = -R; y <= R; y++) {
        for (int x = -R; x <= R; x++) {
            if (std::hypot(x, y) <= R * 0.6 && is_country_road(g.get(cx + x, cy + y))) middle.push_back({cx + x, cy + y});
        }
    }
    const int lanes = 1 + round_int(R / VILLAGE::lanes_per);
    for (int k = 0; k < lanes && !middle.empty(); k++) {
        const auto [sx, sy] = middle[static_cast<size_t>(std::floor(rnd() * middle.size()))];
        const double length = R * (VILLAGE::lane_length[0] + rnd() * (VILLAGE::lane_length[1] - VILLAGE::lane_length[0]));
        double best = 0;
        int most = -1;
        for (int t = 0; t < 8; t++) {
            const double a = TAU * (t + rnd()) / 8;
            int room = 0;
            for (int r = 2; r <= length; r++) {
                for (double side : {-0.35, 0.0, 0.35}) {
                    if (free(round_int(sx + std::cos(a + side) * r), round_int(sy + std::sin(a + side) * r))) room++;
                }
            }
            if (room > most) {
                most = room;
                best = a;
            }
        }
        double a = best, x = sx, y = sy;
        int px = sx, py = sy;
        for (int s = 0; s < length; s++) {
            a += (rnd() - 0.5) * 0.4;
            x += std::cos(a);
            y += std::sin(a);
            const int X = round_int(x), Y = round_int(y);
            if (!free(X, Y) && !(s < 2 && is_country_road(g.get(X, Y)))) break;
            g.line(px, py, X, Y, Type::DIRT_ROAD, free);
            px = X;
            py = Y;
        }
    }

    // Houses beside roads and lanes; the church and the tavern stand nearest the middle.
    struct Lot {
        int x, y;
        double d;
        uint32_t h;
    };
    std::vector<Lot> lots;
    for (int y = 0; y < g.size; y++) {
        for (int x = 0; x < g.size; x++) {
            if (!free(x, y) || plan.outside(x + ox, y + oy) > 0.5) continue;
            for (const auto& s : SIDES) {
                if (is_country_road(g.get(x + s[0], y + s[1]))) {
                    lots.push_back({x, y, std::hypot(x - cx, y - cy), hash(plan.seed, x + ox, y + oy)});
                    break;
                }
            }
        }
    }
    std::stable_sort(lots.begin(), lots.end(), [](const Lot& u, const Lot& v) { return u.d != v.d ? u.d < v.d : u.h < v.h; });
    if (R >= VILLAGE::church_from && !lots.empty()) {
        g.set(lots[0].x, lots[0].y, Type::CHURCH);
        lots.erase(lots.begin());
    }
    if (R >= VILLAGE::tavern_from && lots.size() > 1) {
        g.set(lots[1].x, lots[1].y, Type::TAVERN);
        lots.erase(lots.begin() + 1);
    }
    std::stable_sort(lots.begin(), lots.end(), [](const Lot& u, const Lot& v) { return u.h < v.h; });
    const size_t built = static_cast<size_t>(std::ceil(lots.size() * VILLAGE::built));
    for (size_t k = 0; k < built; k++) {
        g.set(lots[k].x, lots[k].y, k % VILLAGE::barn_every == VILLAGE::barn_every - 1 ? Type::BARN : Type::COTTAGE);
    }
}

}

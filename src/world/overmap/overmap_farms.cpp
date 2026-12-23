#include "world/overmap/overmap_farms.h"

#include "world/overmap/overmap_biomes.h"
#include "world/overmap/overmap_grid.h"
#include "world/overmap/overmap_ground.h"
#include "world/overmap/overmap_sites.h"
#include "world/overmap/overmap_towns.h"

#include <algorithm>
#include <cmath>
#include <functional>

namespace overmap {

namespace {

namespace FARMS {
constexpr int plot = 9;            // average field size, in chunks
constexpr double near_lane = 9;    // farmed within this many chunks of a lane
constexpr double ragged = 6;       // chunks of noise on both distances, so the edge is uneven
constexpr double wild_plots = 0.07;
constexpr double fork = 0.6;       // chance that a lane forks
constexpr size_t min_patch = 60;   // smaller separate patches of farmland are dropped
constexpr int max_gap = 2;         // chunks between one field and the next, or the settlement
constexpr double max_slope = 0.007;
constexpr double hamlet_gap = 11, hamlet_chance = 0.3;
constexpr int hamlet_size[2] = {3, 6};
}

// Farmed all round out to `near` x the radius from the edge, and lanes `lane` x the radius long.
struct Around {
    double near, lane[2];
};

const Around& around(SiteType t) {
    static constexpr Around CITY{0.26, {0.35, 0.75}}, TOWN{0.45, {0.8, 1.4}}, VILLAGE{0.9, {1.2, 2}};
    return t == SiteType::CITY ? CITY : t == SiteType::TOWN ? TOWN : VILLAGE;
}

constexpr std::pair<Type, double> CROPS[3] = {{Type::WHEAT_FIELD, 0.5}, {Type::BARLEY_FIELD, 0.3}, {Type::PLOUGHED_FIELD, 0.2}};

constexpr Type STILL_WATER = Type::OCEAN;
constexpr Type RUNNING_WATER = Type::RIVER;

bool unfarmed(Type t) {
    return t == Type::BARE_ROCK || t == Type::SNOWFIELD || t == Type::DESERT || t == Type::DUNES || t == Type::BOG || t == Type::TUNDRA;
}

bool is_field(Type t) {
    return t == Type::HEDGEROW || t == Type::WHEAT_FIELD || t == Type::BARLEY_FIELD || t == Type::PLOUGHED_FIELD;
}

bool is_way(Type t) {
    return t == Type::DIRT_ROAD || t == Type::STONE_ROAD || t == Type::TRAIL || t == Type::BRIDGE || t == Type::FORD;
}

struct Lane {
    int x, y;
    bool own; // new, drawn after the fields
};

using Outside = std::function<double(double, double)>;

// The first stretch of every road that leads out of the settlement counts as a lane, and so does
// each lane of its own that runs on from a gate with no road. Each chunk shares a side with the next.
std::vector<Lane> layout_lanes(Grid& g, Sequence& rnd, const TownPlan& plan, int ox, int oy, const Outside& outside,
        const std::vector<float>& slope, double lo, double hi) {
    constexpr double STEP = 0.7;
    const int S = g.size;
    std::vector<Lane> out;
    const double length = lo + rnd() * (hi - lo);
    // Follow the roads outwards from the edge. Roads that only pass by are not reached.
    std::vector<int16_t> steps(static_cast<size_t>(S) * S, -1);
    std::vector<std::array<int, 2>> todo;
    for (int y = 0; y < S; y++) {
        for (int x = 0; x < S; x++) {
            if (is_way(g.get(x, y)) && outside(x, y) <= 1.5) {
                steps[y * S + x] = 0;
                todo.push_back({x, y});
            }
        }
    }
    for (size_t q = 0; q < todo.size(); q++) {
        const auto [x, y] = todo[q];
        const int n = steps[y * S + x];
        if (outside(x, y) > 0) out.push_back({x, y, false});
        if (n >= length) continue;
        const int next[4][2] = {{x + 1, y}, {x - 1, y}, {x, y + 1}, {x, y - 1}};
        for (const auto& [a, b] : next) {
            if (g.inside(a, b) && steps[b * S + a] < 0 && is_way(g.get(a, b))) {
                steps[b * S + a] = static_cast<int16_t>(n + 1);
                todo.push_back({a, b});
            }
        }
    }

    std::function<void(double, double, double, double, bool)> run = [&](double x, double y, double heading, double len, bool may_fork) {
        const double fork = may_fork && rnd() < FARMS::fork ? len * 0.35 : 1e18;
        double a = heading;
        bool forked = false;
        int px = round_int(x), py = round_int(y);
        for (double s = 0; s < len; s += STEP) {
            a += (rnd() - 0.5) * 0.22 + (heading - a) * 0.06; // wander, but keep the general direction
            x += std::cos(a) * STEP;
            y += std::sin(a) * STEP;
            const int X = round_int(x), Y = round_int(y);
            // Wades rivers; stops at anything else in its way and at steep rock.
            bool blocked = false;
            g.line(px, py, X, Y, Type::DIRT_ROAD, [&](int cx, int cy) {
                if (blocked || (cx == px && cy == py)) return false;
                const Type here = g.get(cx, cy);
                const bool open = here == Type::NONE || here == RUNNING_WATER;
                const bool street = here == Type::ROAD || here == Type::ALLEY || here == Type::GATE || here == Type::BRIDGE;
                if (!g.inside(cx, cy) || here == STILL_WATER || is_way(here) ||
                        (outside(cx, cy) > 2 && (!open || slope[cy * S + cx] > FARMS::max_slope * 2))) {
                    blocked = true;
                } else if (!street) {
                    out.push_back({cx, cy, true});
                }
                return false;
            });
            if (blocked) return;
            px = X;
            py = Y;
            if (!forked && s > fork) {
                forked = true;
                const double side = rnd() < 0.5 ? -1 : 1;
                run(x, y, a + side * (0.6 + rnd() * 0.4), len * 0.5, false);
            }
        }
    };
    for (const TownEnd& e : plan.ends) {
        if (!e.road) run(e.x - ox, e.y - oy, e.a, lo + rnd() * (hi - lo), true);
    }
    return out;
}

// Voronoi plots, farmed near the edge and the lanes, parted by hedgerows.
void layout_fields(Grid& g, uint32_t seed, Sequence& rnd, double near, const Outside& outside,
        const std::function<bool(int, int)>& can_farm, const std::function<bool(int, int)>& fertile, const std::vector<Lane>& lanes) {
    const int S = g.size, P = FARMS::plot, n = (S + P - 1) / P;
    auto lane_distance = [&](double x, double y) {
        double d = 1e18;
        for (const Lane& l : lanes) d = std::min(d, (l.x - x) * (l.x - x) + (l.y - y) * (l.y - y));
        return std::sqrt(d);
    };
    auto pick_crop = [](double r) {
        for (const auto& [crop, share] : CROPS) {
            if ((r -= share) < 0) return crop;
        }
        return CROPS[0].first;
    };

    struct Plot {
        double x, y;
        Type crop; // NONE = wild
    };
    std::vector<Plot> plots;
    for (int j = 0; j < n; j++) {
        for (int i = 0; i < n; i++) {
            const double x = (i + 0.12 + 0.76 * rnd()) * P;
            const double y = (j + 0.12 + 0.76 * rnd()) * P;
            const bool wild = rnd() < FARMS::wild_plots;
            const Type crop = pick_crop(rnd());
            const double d = outside(x, y);
            const double reach = std::max(near - d, FARMS::near_lane - lane_distance(x, y)) + FARMS::ragged * fbm(seed, x, y, 30, 2, 150) / 0.4;
            const bool farmed = d > -P && reach > 0 && !wild && fertile(round_int(x), round_int(y));
            plots.push_back({x, y, farmed ? crop : Type::NONE});
        }
    }
    // Each chunk belongs to its nearest plot; about as near to a second one is the hedge between.
    std::vector<Type> field(static_cast<size_t>(S) * S, Type::NONE);
    for (int y = 0; y < S; y++) {
        for (int x = 0; x < S; x++) {
            const int i = x / P, j = y / P;
            const Plot* own = nullptr;
            double d1 = 1e18, d2 = 1e18;
            for (int b = std::max(0, j - 2); b <= std::min(n - 1, j + 2); b++) {
                for (int a = std::max(0, i - 2); a <= std::min(n - 1, i + 2); a++) {
                    const Plot& p = plots[b * n + a];
                    const double d = std::hypot(p.x - x, p.y - y);
                    if (d < d1) {
                        d2 = d1;
                        d1 = d;
                        own = &p;
                    } else if (d < d2) {
                        d2 = d;
                    }
                }
            }
            if (own->crop != Type::NONE && can_farm(x, y)) field[y * S + x] = d2 - d1 < 0.95 ? Type::HEDGEROW : own->crop;
        }
    }
    // Leave out patches that are too small.
    std::vector<uint8_t> seen(field.size(), 0);
    for (int start = 0; start < static_cast<int>(field.size()); start++) {
        if (field[start] == Type::NONE || seen[start]) continue;
        std::vector<int> patch{start};
        seen[start] = 1;
        for (size_t k = 0; k < patch.size(); k++) {
            const int x = patch[k] % S, y = patch[k] / S;
            const int next[4][2] = {{x + 1, y}, {x - 1, y}, {x, y + 1}, {x, y - 1}};
            for (const auto& [a, b] : next) {
                const int q = b * S + a;
                if (g.inside(a, b) && field[q] != Type::NONE && !seen[q]) {
                    seen[q] = 1;
                    patch.push_back(q);
                }
            }
        }
        if (patch.size() < FARMS::min_patch) {
            for (int q : patch) field[q] = Type::NONE;
        }
    }
    // Draw what hangs together with the settlement: out from its edge, field by field, with at
    // most max_gap chunks (a road, a stream) between one and the next.
    const int M = FARMS::max_gap + 1;
    std::vector<uint8_t> joined(field.size(), 0);
    std::vector<int> todo;
    for (int y = 0; y < S; y++) {
        for (int x = 0; x < S; x++) {
            if (outside(x, y) <= 1.5) {
                joined[y * S + x] = 1;
                todo.push_back(y * S + x);
            }
        }
    }
    for (size_t k = 0; k < todo.size(); k++) {
        const int i = todo[k];
        if (field[i] != Type::NONE) g.c[i] = field[i];
        const int x = i % S, y = i / S;
        for (int b = std::max(0, y - M); b <= std::min(S - 1, y + M); b++) {
            for (int a = std::max(0, x - M); a <= std::min(S - 1, x + M); a++) {
                const int q = b * S + a;
                if (field[q] != Type::NONE && !joined[q]) {
                    joined[q] = 1;
                    todo.push_back(q);
                }
            }
        }
    }
}

// Groups of farmhouses, every third building a barn, on field chunks beside a lane.
void layout_hamlets(Grid& g, Sequence& rnd, const std::vector<Lane>& lanes) {
    auto by_lane = [&](int x, int y) {
        const int next[4][2] = {{x + 1, y}, {x - 1, y}, {x, y + 1}, {x, y - 1}};
        for (const auto& [a, b] : next) {
            const Type t = g.get(a, b);
            if (t == Type::DIRT_ROAD || t == Type::STONE_ROAD) return true;
        }
        return false;
    };
    std::vector<const Lane*> centres;
    for (const Lane& l : lanes) {
        if (rnd() < FARMS::hamlet_chance &&
                std::all_of(centres.begin(), centres.end(), [&](const Lane* c) { return std::hypot(c->x - l.x, c->y - l.y) > FARMS::hamlet_gap; })) {
            centres.push_back(&l);
        }
    }
    const int lo = FARMS::hamlet_size[0], hi = FARMS::hamlet_size[1];
    for (const Lane* c : centres) {
        int left = lo + static_cast<int>(std::floor(rnd() * (hi - lo + 1)));
        for (int tries = 0; tries < 40 && left > 0; tries++) {
            const int x = c->x + round_int((rnd() - 0.5) * 7);
            const int y = c->y + round_int((rnd() - 0.5) * 7);
            if (is_field(g.get(x, y)) && by_lane(x, y)) {
                g.set(x, y, left % 3 == 0 ? Type::BARN : Type::FARMHOUSE);
                left--;
            }
        }
    }
}

}

double farm_reach(const Site& p_site) {
    return p_site.radius * around(p_site.type).lane[1] + FARMS::near_lane + 3;
}

void layout_farmland(Grid& g, Ground& ground, uint32_t seed, const TownPlan& plan, int ox, int oy, const std::vector<float>& slope) {
    const Site& site = *plan.site;
    const Around& A = around(site.type);
    const int R = site.radius;
    Sequence rnd{hash(plan.seed, STREAM_FARM)};
    const Outside outside = [&](double x, double y) { return plan.outside(x + ox, y + oy); };
    const std::vector<Lane> lanes = layout_lanes(g, rnd, plan, ox, oy, outside, slope, A.lane[0] * R, A.lane[1] * R);
    // Is the ground at a field's middle any good? Looked up only for fields that are in reach.
    auto fertile = [&](int x, int y) {
        const BiomeSite s = ground.site(x + ox, y + oy);
        return s.e > 0 && !unfarmed(biome_at(seed, x + ox, y + oy, s));
    };
    auto can_farm = [&](int x, int y) {
        return g.get(x, y) == Type::NONE && outside(x, y) > 0.5 && slope[y * g.size + x] <= FARMS::max_slope;
    };
    layout_fields(g, hash(seed, ox, oy), rnd, A.near * R, outside, can_farm, fertile, lanes);
    // Lanes of its own run from the street through the last row of houses, and wade rivers at a ford.
    for (const Lane& l : lanes) {
        if (!l.own) continue;
        const Type here = g.get(l.x, l.y);
        g.set(l.x, l.y, here == RUNNING_WATER ? Type::FORD : here == Type::WALL ? Type::GATE : Type::DIRT_ROAD);
    }
    if (site.type == SiteType::VILLAGE) return;
    std::vector<Lane> far;
    for (const Lane& l : lanes) {
        if (outside(l.x, l.y) > 5) far.push_back(l);
    }
    layout_hamlets(g, rnd, far);
}

}

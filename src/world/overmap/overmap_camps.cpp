#include "world/overmap/overmap_camps.h"

#include "world/overmap/overmap_grid.h"
#include "world/overmap/overmap_heap.h"
#include "world/overmap/overmap_sites.h"
#include "world/overmap/overmap_towns.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace overmap {

namespace {

constexpr double PI = TAU / 2;
constexpr size_t SCRAP = 14; // smaller pieces cut off from the rest, by a river mostly, are left out
constexpr int BIG = 11;      // barbarian settlements of at least this radius have more of everything

// How a settlement's own grid marks the water under it.
constexpr Type STILL_WATER = Type::OCEAN;
constexpr Type RUNNING_WATER = Type::RIVER;

bool is_water(Type t) {
    return t == STILL_WATER || t == RUNNING_WATER;
}

bool is_fixed_type(Type t) {
    return t == Type::DIRT_ROAD || t == Type::STONE_ROAD || t == Type::BRIDGE || t == Type::FORD;
}

using Over = std::vector<Type>; // empty: anything

struct Circle {
    double x, y, r;
};

struct Gate {
    int x, y;
    double a;
};

// The outline's chunks in drawing order, and the gates where ways of the world come through it.
struct Ring {
    std::vector<int> cells;
    std::unordered_set<int> has;
    std::vector<Gate> gates; // never empty
};

// Everything the layouts share: the grid, with helpers to draw on it. Water and the roads of the
// world stay as they are; trails that lead in may be built over.
class Brush {
public:
    Brush(Grid& p_grid, const TownPlan& p_plan, int p_ox, int p_oy) :
            g(p_grid),
            world(p_grid.c),
            plan(p_plan),
            seed(p_plan.seed),
            ox(p_ox),
            oy(p_oy),
            S(p_grid.size),
            cx(p_plan.site->x - p_ox),
            cy(p_plan.site->y - p_oy),
            R(p_plan.site->radius),
            rnd{p_plan.seed} {}

    Grid& g;
    const std::vector<Type> world;
    const TownPlan& plan;
    const uint32_t seed;
    const int ox, oy, S, cx, cy, R;
    Sequence rnd;

    Type get(int x, int y) const { return g.get(x, y); }
    bool way(int x, int y) const { return g.inside(x, y) && (world[y * S + x] == Type::TRAIL || is_fixed_type(world[y * S + x])); }
    bool fixed(int x, int y) const { return is_fixed_type(world[y * S + x]); }
    bool water(int x, int y) const { return !g.inside(x, y) || is_water(world[y * S + x]); }
    double outside(double x, double y) const { return std::hypot(x - cx, y - cy) - plan.outer_radius(std::atan2(y - cy, x - cx)); }
    double outer(double a) const { return plan.outer_radius(a); }
    double roll(int x, int y, int n) const { return unit(seed, x + ox, y + oy, n); }

    // Sets a chunk; over: only where one of these types is (NONE: untouched ground or a trail).
    bool put(int x, int y, Type v, const Over& over = {}) {
        if (!g.inside(x, y) || fixed(x, y)) return false;
        const Type here = get(x, y);
        if (is_water(here)) {
            if (v == Type::DIRT_ROAD && here == RUNNING_WATER) g.set(x, y, Type::FORD);
            return false;
        }
        const Type as = here == Type::TRAIL ? Type::NONE : here;
        if (!over.empty() && std::find(over.begin(), over.end(), as) == over.end()) return false;
        g.set(x, y, v);
        return true;
    }

    template <typename Fn>
    void each(Fn fn) {
        for (int y = 0; y < S; y++) {
            for (int x = 0; x < S; x++) fn(x, y);
        }
    }

    void disc(double x, double y, double r, Type v, const Over& over = {}) {
        for (int b = static_cast<int>(std::floor(y - r)); b <= y + r; b++) {
            for (int a = static_cast<int>(std::floor(x - r)); a <= x + r; a++) {
                if (std::hypot(a - x, b - y) <= r) put(a, b, v, over);
            }
        }
    }

    // A winding path whose chunks share sides; it wades rivers.
    void path(double x0, double y0, double x1, double y1, double bend, Type v = Type::DIRT_ROAD, const Over& over = {}) {
        const double len = std::hypot(x1 - x0, y1 - y0), phase = rnd() * TAU;
        const int n = std::max(1, static_cast<int>(std::ceil(len / 2)));
        int px = round_int(x0), py = round_int(y0);
        for (int k = 1; k <= n; k++) {
            const double t = static_cast<double>(k) / n;
            const double w = len ? std::sin(t * TAU * 1.2 + phase) * bend * std::sin(t * PI) / len : 0;
            const int x = round_int(x0 + (x1 - x0) * t - (y1 - y0) * w), y = round_int(y0 + (y1 - y0) * t + (x1 - x0) * w);
            g.line(px, py, x, y, v, [&](int a, int b) {
                put(a, b, v, over);
                return false;
            });
            px = x;
            py = y;
        }
    }

    // A w x h building where all of it fits, as near to (x, y) as possible; returns its corner.
    std::optional<std::array<int, 2>> build(double x, double y, int w, int h, Type v, const Over& over) {
        static const std::vector<std::array<int, 2>> spots = [] {
            std::vector<std::array<int, 2>> out;
            for (int b = -6; b <= 6; b++) {
                for (int a = -6; a <= 6; a++) out.push_back({a, b});
            }
            std::stable_sort(out.begin(), out.end(), [](const auto& p, const auto& q) { return std::hypot(p[0], p[1]) < std::hypot(q[0], q[1]); });
            return out;
        }();
        for (const auto& [a, b] : spots) {
            const int X = round_int(x - (w - 1) / 2.0) + a, Y = round_int(y - (h - 1) / 2.0) + b;
            bool free = true;
            for (int j = 0; j < h && free; j++) {
                for (int i = 0; i < w && free; i++) {
                    free = !water(X + i, Y + j) && !fixed(X + i, Y + j) &&
                        std::find(over.begin(), over.end(), get(X + i, Y + j)) != over.end();
                }
            }
            if (!free) continue;
            for (int j = 0; j < h; j++) {
                for (int i = 0; i < w; i++) put(X + i, Y + j, v);
            }
            return std::array<int, 2>{X, Y};
        }
        return std::nullopt;
    }

    // Turns some chunks of one type into others, e.g. shacks into stores.
    void convert(Type from, std::initializer_list<std::pair<Type, int>> list) {
        std::vector<std::array<int, 2>> found;
        each([&](int x, int y) {
            if (get(x, y) == from) found.push_back({x, y});
        });
        std::stable_sort(found.begin(), found.end(), [&](const auto& p, const auto& q) { return roll(p[0], p[1], 21) < roll(q[0], q[1], 21); });
        size_t next = 0;
        for (const auto& [v, count] : list) {
            for (int k = 0; k < count && next < found.size(); k++, next++) put(found[next][0], found[next][1], v);
        }
    }

    // Middles for clearings or rings of tents: the centre with radius `middle`, then up to `count`
    // around it on dry ground, clear of each other; size() gives the radius of one.
    template <typename Size>
    std::vector<Circle> circles(int count, double middle, Size size) {
        std::vector<Circle> out{{static_cast<double>(cx), static_cast<double>(cy), middle}};
        const double start = rnd() * TAU;
        for (int t = 0; t < count * 5 && static_cast<int>(out.size()) <= count; t++) {
            const int round = t / count;
            const double a = start + t * TAU / count + round * 0.4;
            const double d = outer(a) * (0.95 - 0.12 * round + 0.1 * rnd());
            const double r = size();
            const double x = cx + std::cos(a) * d, y = cy + std::sin(a) * d;
            int wet = 0;
            for (int b = -2; b <= 2; b++) {
                for (int c = -2; c <= 2; c++) wet += water(round_int(x + c), round_int(y + b));
            }
            if (wet <= 6 && !water(round_int(x), round_int(y)) &&
                    std::all_of(out.begin(), out.end(), [&](const Circle& q) { return std::hypot(q.x - x, q.y - y) > q.r + r + 1.2; })) {
                out.push_back({x, y, r});
            }
        }
        return out;
    }

    Ring ring() {
        Ring out;
        auto gate = [&](int x, int y) { return Gate{x, y, std::atan2(y - cy, x - cx)}; };
        g.radial(cx, cy, 0, TAU, [&](double a) { return outer(a); }, Type::LOG_WALL, [&](int x, int y) {
            if (g.inside(x, y) && out.has.insert(y * S + x).second) out.cells.push_back(y * S + x);
            return false;
        });
        // Follow the ways in from outside until they meet the outline.
        std::vector<std::array<int, 2>> todo;
        std::vector<uint8_t> seen(static_cast<size_t>(S) * S, 0);
        each([&](int x, int y) {
            if (way(x, y) && outside(x, y) > 1.6 && !out.has.count(y * S + x)) {
                seen[y * S + x] = 1;
                todo.push_back({x, y});
            }
        });
        for (size_t q = 0; q < todo.size(); q++) {
            const auto [x, y] = todo[q];
            const int next[4][2] = {{x + 1, y}, {x - 1, y}, {x, y + 1}, {x, y - 1}};
            for (const auto& [u, v] : next) {
                if (!way(u, v) || seen[v * S + u]) continue;
                seen[v * S + u] = 1;
                if (!out.has.count(v * S + u)) {
                    todo.push_back({u, v});
                } else if (std::all_of(out.gates.begin(), out.gates.end(), [&](const Gate& p) { return std::abs(p.x - u) + std::abs(p.y - v) > 4; })) {
                    out.gates.push_back(gate(u, v));
                }
            }
        }
        if (out.gates.empty()) { // no road leads here
            std::vector<int> dry;
            for (int i : out.cells) {
                if (!water(i % S, i / S)) dry.push_back(i);
            }
            const std::vector<int>& from = dry.empty() ? out.cells : dry;
            const int i = from.empty() ? cy * S + cx : from[static_cast<size_t>(std::floor(rnd() * from.size()))];
            out.gates.push_back(gate(i % S, i / S));
        }
        return out;
    }

    // Makes sure one can walk from a gate to the hall: the cheapest way through, with whatever stands
    // on it cleared. Open ground costs least; a river is forded; the wall is only cut behind the gate.
    void open_gate(const Ring& ring, const Gate& gate, Type ground, const Over& open, Type hall) {
        const int start = gate.y * S + gate.x;
        Over free = open;
        free.insert(free.end(), {ground, Type::DIRT_ROAD, Type::GATE, Type::FORD, Type::BRIDGE, Type::STONE_ROAD, Type::TRAIL});
        auto is_free = [&](Type t) { return std::find(free.begin(), free.end(), t) != free.end(); };
        constexpr double INF = 1e18;
        auto cost = [&](int i) {
            const Type v = g.c[i];
            if (i == start || v == hall) return 1.0;
            if (ring.has.count(i)) {
                if (v == Type::GATE) return 1.0;
                return !is_water(v) && std::hypot(i % S - gate.x, i / S - gate.y) < 3 ? 6.0 : INF;
            }
            if (outside(i % S, i / S) > 0) return INF;
            if (is_free(v)) return 1.0;
            if (v == Type::SHACK || v == Type::LONGHOUSE) return 4.0;
            if (v == RUNNING_WATER) return 8.0;
            return v == Type::NONE || v == Type::TRODDEN_GRASS ? 2.0 : INF;
        };
        put(gate.x, gate.y, Type::GATE);
        std::unordered_map<int, double> best{{start, 0}};
        std::unordered_map<int, int> from;
        MinHeap<int> heap;
        heap.push(0, start);
        while (!heap.empty()) {
            const int i = heap.pop(), x = i % S, y = i / S;
            if (g.c[i] == hall) {
                for (auto it = from.find(i); it != from.end() && it->second != start; it = from.find(it->second)) {
                    const int q = it->second;
                    if (ring.has.count(q) || !is_free(g.c[q])) {
                        put(q % S, q / S, ring.has.count(q) ? Type::GATE : g.c[q] == RUNNING_WATER ? Type::DIRT_ROAD : ground);
                    }
                }
                return;
            }
            const int next[4][2] = {{x + 1, y}, {x - 1, y}, {x, y + 1}, {x, y - 1}};
            for (const auto& [u, v] : next) {
                if (!g.inside(u, v)) continue;
                const int j = v * S + u;
                const double c = best[i] + cost(j);
                auto known = best.find(j);
                if (c < (known != best.end() ? known->second : INF)) {
                    best[j] = c;
                    from[j] = i;
                    heap.push(c, j);
                }
            }
        }
    }

    // Takes away pieces cut off from the rest, unless they hold the hall.
    void drop_scraps(Type hall) {
        std::vector<uint8_t> seen(g.c.size(), 0);
        for (int i = 0; i < static_cast<int>(g.c.size()); i++) {
            if (seen[i] || g.c[i] == world[i]) continue;
            std::vector<int> piece{i};
            seen[i] = 1;
            for (size_t k = 0; k < piece.size(); k++) {
                for (int dy = -1; dy <= 1; dy++) {
                    for (int dx = -1; dx <= 1; dx++) {
                        const int x = piece[k] % S + dx, y = piece[k] / S + dy, j = y * S + x;
                        if (g.inside(x, y) && !seen[j] && g.c[j] != world[j]) {
                            seen[j] = 1;
                            piece.push_back(j);
                        }
                    }
                }
            }
            if (piece.size() < SCRAP && std::none_of(piece.begin(), piece.end(), [&](int q) { return g.c[q] == hall; })) {
                for (int q : piece) g.c[q] = world[q];
            }
        }
    }

    // The last stretch of the trail becomes a path, also where something was put on it.
    void trail_in() {
        each([&](int x, int y) {
            if (way(x, y) && get(x, y) != Type::TRAMPLED_EARTH && (outside(x, y) < 0 || get(x, y) != Type::TRAIL)) put(x, y, Type::DIRT_ROAD);
        });
    }

    // A watchtower on the wall chunk nearest an angle, if there is wall there.
    void tower(const Ring& ring, double angle, Type wall) {
        int best = -1;
        double least = 0.35;
        for (int i : ring.cells) {
            if (g.c[i] != wall) continue;
            const double a = std::atan2(i / S - cy, i % S - cx) - angle, d = std::abs(std::atan2(std::sin(a), std::cos(a)));
            if (d < least) {
                least = d;
                best = i;
            }
        }
        if (best >= 0) put(best % S, best / S, Type::WATCHTOWER);
    }
};

// The middle of the side of a w x h building at (x, y) that looks towards an angle.
std::array<int, 2> front_door(const std::array<int, 2>& at, int w, int h, double angle) {
    const double c = std::cos(angle), s = std::sin(angle);
    if (std::abs(c) >= std::abs(s)) return {c > 0 ? at[0] + w - 1 : at[0], at[1] + (h >> 1)};
    return {at[0] + (w >> 1), s > 0 ? at[1] + h - 1 : at[1]};
}

void layout_fort(Brush& b) {
    const bool castle = b.plan.style == CampStyle::CASTLE;
    const Type wall = castle ? Type::WALL : Type::LOG_WALL;
    const int S = b.S, R = b.R, cx = b.cx, cy = b.cy;
    const Ring ring = b.ring();
    const double phase = b.rnd() * TAU;
    const Gate gate = ring.gates[0];
    b.each([&](int x, int y) {
        if (!ring.has.count(y * S + x) && b.outside(x, y) < 0) b.put(x, y, Type::TRAMPLED_EARTH);
    });
    // A ruined wall has fallen stretches that can be climbed through.
    for (int i : ring.cells) {
        const double a = std::atan2(i / S - cy, i % S - cx);
        b.put(i % S, i / S, castle && std::sin(a * 3 + phase) + std::sin(a * 7 + phase * 2) > 1.05 ? Type::FALLEN_WALL : wall);
    }
    const std::optional<std::array<int, 2>> keep = castle ? b.build(cx, cy, 5, 5, Type::WALL, {Type::TRAMPLED_EARTH}) : std::nullopt;
    if (keep) {
        for (int y = 1; y < 4; y++) {
            for (int x = 1; x < 4; x++) b.put((*keep)[0] + x, (*keep)[1] + y, Type::BOSS_HALL);
        }
    } else {
        const double bx = cx - std::cos(gate.a) * R * 0.25, by = cy - std::sin(gate.a) * R * 0.25;
        if (!b.build(bx, by, 3, 2, Type::BOSS_HALL, {Type::TRAMPLED_EARTH})) b.build(bx, by, 2, 1, Type::BOSS_HALL, {Type::TRAMPLED_EARTH});
    }
    // Shacks lean against the wall, with a loose second row in front of them.
    b.each([&](int x, int y) {
        if (b.get(x, y) != Type::TRAMPLED_EARTH) return;
        const double d = -b.outside(x, y), middle = std::hypot(x - cx, y - cy);
        if ((d < 1.9 && b.roll(x, y, 1) < 0.82) || (middle > 2.6 && d > 2.9 && d < 4.2 && b.roll(x, y, 2) < 0.6)) b.put(x, y, Type::SHACK);
    });
    if (!castle) b.build(cx + std::cos(gate.a) * 1.6, cy + std::sin(gate.a) * 1.6, 1, 1, Type::CAMPFIRE, {Type::TRAMPLED_EARTH});
    if (keep) {
        const auto [x, y] = front_door(*keep, 5, 5, gate.a);
        b.put(x, y, Type::GATE);
    }
    for (const Gate& q : ring.gates) b.open_gate(ring, q, Type::TRAMPLED_EARTH, {}, Type::BOSS_HALL);
    for (double side : {-1.8 / R, 1.8 / R, -2.2, 2.2}) b.tower(ring, gate.a + side, wall);
    b.drop_scraps(Type::BOSS_HALL);
    b.convert(Type::SHACK, {{Type::LOOT_STORE, 1 + round_int(R / 3.0)}, {Type::PRISON_CAGE, 2}});
}

void layout_hideout(Brush& b) {
    const int S = b.S, R = b.R, cx = b.cx, cy = b.cy;
    const Ring ring = b.ring();
    const Gate gate = ring.gates[0];
    b.trail_in();
    const std::vector<Circle> spots = b.circles(4 + round_int(R / 3.0), 2.6, [&] { return 1.4 + b.rnd() * 0.7; });
    for (size_t k = 1; k < spots.size(); k++) b.path(cx, cy, spots[k].x, spots[k].y, 1.4);
    for (const Circle& c : spots) {
        b.disc(c.x, c.y, c.r, Type::TRAMPLED_EARTH, {Type::NONE});
        b.each([&](int x, int y) {
            const double d = std::hypot(x - c.x, y - c.y);
            if (d > c.r - 0.5 && d <= c.r + 0.9 && b.roll(x, y, 3) < 0.62) b.put(x, y, Type::SHACK, {Type::NONE, Type::TRAMPLED_EARTH});
        });
    }
    b.build(cx, cy, 2, 2, Type::BOSS_HALL, {Type::TRAMPLED_EARTH, Type::SHACK, Type::NONE, Type::DIRT_ROAD});
    b.build(cx, cy, 1, 1, Type::CAMPFIRE, {Type::TRAMPLED_EARTH});
    // The wall only bars the way in.
    for (int i : ring.cells) {
        const int x = i % S, y = i / S;
        if (std::any_of(ring.gates.begin(), ring.gates.end(), [&](const Gate& q) { return std::hypot(q.x - x, q.y - y) <= R * 0.7; })) {
            b.put(x, y, Type::LOG_WALL, {Type::NONE, Type::TRAMPLED_EARTH, Type::SHACK});
        }
    }
    for (const Gate& q : ring.gates) b.open_gate(ring, q, Type::DIRT_ROAD, {Type::TRAMPLED_EARTH}, Type::BOSS_HALL);
    for (double side : {-0.65, 0.65}) b.tower(ring, gate.a + side, Type::LOG_WALL);
    b.drop_scraps(Type::BOSS_HALL);
    b.convert(Type::SHACK, {{Type::LOOT_STORE, 2}, {Type::PRISON_CAGE, 2}});
}

void layout_clan(Brush& b) {
    const int S = b.S, R = b.R, cx = b.cx, cy = b.cy;
    Ring ring = b.ring();
    auto on = [&](int x, int y) { return b.g.inside(x, y) && ring.has.count(y * S + x) > 0; };
    const Gate gate = ring.gates[0];
    b.each([&](int x, int y) {
        if (!on(x, y) && b.outside(x, y) < 0) b.put(x, y, Type::TRODDEN_GRASS);
    });
    for (int i : ring.cells) b.put(i % S, i / S, Type::LOG_WALL);
    auto beside = [&](int x, int y) {
        for (int v = -1; v <= 1; v++) {
            for (int u = -1; u <= 1; u++) {
                if (on(x + u, y + v)) return true;
            }
        }
        return false;
    };
    b.each([&](int x, int y) {
        if (!on(x, y) && b.outside(x, y) > 0 && !b.way(x, y) && beside(x, y)) b.put(x, y, Type::EARTH_BANK, {Type::NONE});
    });
    // Bigger forts with one gate have a second at the back, unless there is water behind it.
    const double behind = gate.a + PI;
    bool dry_behind = true;
    for (int d : {0, 2, 4, 6}) {
        const double r = b.outer(behind) + d;
        dry_behind = dry_behind && !b.water(round_int(cx + std::cos(behind) * r), round_int(cy + std::sin(behind) * r));
    }
    if (R >= BIG && ring.gates.size() == 1 && dry_behind) {
        const double a = behind, r = b.outer(a);
        auto far = [&](int i) { return std::hypot(i % S - cx - std::cos(a) * r, i / S - cy - std::sin(a) * r); };
        int pick = -1;
        for (int i : ring.cells) {
            if (!b.water(i % S, i / S) && (pick < 0 || far(i) < far(pick))) pick = i;
        }
        if (pick >= 0) {
            const int x = pick % S, y = pick / S;
            ring.gates.push_back({x, y, a});
            b.path(x, y, x + std::cos(a) * 3, y + std::sin(a) * 3, 0, Type::DIRT_ROAD, {Type::EARTH_BANK, Type::NONE});
        }
    }
    b.build(cx, cy, 4, 2, Type::CHIEF_HALL, {Type::TRODDEN_GRASS});
    for (const Gate& q : ring.gates) b.open_gate(ring, q, Type::DIRT_ROAD, {}, Type::CHIEF_HALL);
    b.build(cx, cy + 2.5, 1, 1, Type::CAMPFIRE, {Type::TRODDEN_GRASS});
    for (const auto& [x, y] : {std::array<int, 2>{2, -3}, std::array<int, 2>{-2, -3}, std::array<int, 2>{-4, 1}}) {
        b.build(cx + x, cy + y, 1, 1, Type::STANDING_STONE, {Type::TRODDEN_GRASS});
    }
    b.drop_scraps(Type::CHIEF_HALL);
    // Longhouses, three chunks long, in rings around the hall.
    const std::vector<std::pair<double, int>> rows = R >= BIG ? std::vector<std::pair<double, int>>{{0.5, 7}, {0.79, 13}}
                                                              : std::vector<std::pair<double, int>>{{0.68, 10}};
    for (const auto& [share, count] : rows) {
        for (int k = 0; k < count; k++) {
            const double a = gate.a + (k + 0.5) / count * TAU, r = b.outer(a) * share;
            const int x = round_int(cx + std::cos(a) * r), y = round_int(cy + std::sin(a) * r);
            const bool upright = std::abs(std::cos(a)) < 0.7;
            bool fits = true;
            for (int q = -1; q <= 1; q++) fits = fits && b.get(upright ? x : x + q, upright ? y + q : y) == Type::TRODDEN_GRASS;
            if (!fits) continue;
            for (int q = -1; q <= 1; q++) b.put(upright ? x : x + q, upright ? y + q : y, Type::LONGHOUSE);
        }
    }
    // Animal pens outside the bank.
    int pens = R >= BIG ? 2 : 1;
    for (int k = 0; k < 14 && pens; k++) {
        const double a = gate.a + (k % 2 ? -1 : 1) * (1 + (k >> 1) * 0.35), r = b.outer(a) + 5;
        const int x = round_int(cx + std::cos(a) * r), y = round_int(cy + std::sin(a) * r);
        bool open = true;
        for (int v = -2; v <= 2 && open; v++) {
            for (int u = -2; u <= 3 && open; u++) open = b.get(x + u, y + v) == Type::NONE && !b.water(x + u, y + v);
        }
        if (!open) continue;
        for (int v = -2; v <= 2; v++) {
            for (int u = -2; u <= 3; u++) b.put(x + u, y + v, std::abs(v) == 2 || u == -2 || u == 3 ? Type::FENCE : Type::ANIMAL_PEN);
        }
        pens--;
    }
}

void layout_tents(Brush& b) {
    const int cx = b.cx, cy = b.cy;
    const std::vector<Circle> rings = b.circles(b.R >= BIG ? 7 : 5, 3.4, [&] { return 1.7 + b.rnd() * 0.7; });
    for (size_t k = 1; k < rings.size(); k++) b.path(cx, cy, rings[k].x, rings[k].y, 0.8);
    for (size_t k = 0; k < rings.size(); k++) {
        const Circle& c = rings[k];
        b.disc(c.x, c.y, c.r - 0.4, k ? Type::ANIMAL_PEN : Type::TRAMPLED_EARTH);
        const int tents = round_int(c.r * (k ? 3.6 : 4.2));
        for (int t = 0; t < tents; t++) {
            const double a = (t + 0.5) / tents * TAU;
            b.put(round_int(c.x + std::cos(a) * (c.r + 0.5)), round_int(c.y + std::sin(a) * (c.r + 0.5)), t % 3 ? Type::FAMILY_TENT : Type::STORE_TENT, {Type::NONE});
        }
    }
    b.trail_in();
    b.build(cx, cy - 1, 2, 2, Type::CHIEF_HALL, {Type::TRAMPLED_EARTH});
    b.build(cx + 1, cy + 1, 1, 1, Type::WELL, {Type::TRAMPLED_EARTH});
    b.build(cx - 1, cy + 1, 1, 1, Type::CAMPFIRE, {Type::TRAMPLED_EARTH});
}

void layout_jungle(Brush& b) {
    const int cx = b.cx, cy = b.cy;
    std::vector<Circle> outer = b.circles(b.R >= BIG ? 7 : 5, 4.4, [&] { return 1.8 + b.rnd() * 0.8; });
    outer.erase(outer.begin());
    for (size_t k = 0; k < outer.size(); k++) { // garden patches behind two of three clearings
        if (k % 3 == 2) continue;
        const double a = std::atan2(outer[k].y - cy, outer[k].x - cx) + 0.3;
        b.disc(outer[k].x + std::cos(a) * 3.2, outer[k].y + std::sin(a) * 3.2, 2.1, Type::GARDEN_PATCH, {Type::NONE});
    }
    b.trail_in();
    for (size_t k = 0; k < outer.size(); k++) {
        b.path(cx, cy, outer[k].x, outer[k].y, 1.8);
        if (k % 2 && k + 1 < outer.size()) b.path(outer[k].x, outer[k].y, outer[k + 1].x, outer[k + 1].y, 1);
    }
    for (const Circle& c : outer) {
        b.each([&](int u, int v) {
            const double d = std::hypot(u - c.x, v - c.y);
            if (d <= c.r && !(b.get(u, v) == Type::DIRT_ROAD && d > c.r - 1)) {
                b.put(u, v, d > c.r - 1 && b.roll(u, v, 4) < 0.75 ? Type::JUNGLE_HUT : Type::TRODDEN_GRASS);
            }
        });
    }
    b.disc(cx, cy, 3.6, Type::TRODDEN_GRASS);
    if (const auto shrine = b.build(cx, cy, 3, 3, Type::STONE_SHRINE, {Type::TRODDEN_GRASS})) b.put((*shrine)[0] + 1, (*shrine)[1] + 1, Type::CAMPFIRE);
    b.build(cx + 2.5, cy - 1.5, 2, 2, Type::CHIEF_HALL, {Type::TRODDEN_GRASS});
    for (int k = 0; k < 9; k++) {
        const double a = k / 9.0 * TAU;
        b.put(round_int(cx + std::cos(a) * 4), round_int(cy + std::sin(a) * 4), Type::JUNGLE_HUT, {Type::TRODDEN_GRASS, Type::NONE});
    }
}

}

void layout_camp(Grid& g, const TownPlan& plan, int ox, int oy) {
    Brush b(g, plan, ox, oy);
    switch (plan.style) {
        case CampStyle::HIDEOUT: layout_hideout(b); break;
        case CampStyle::NORTH: layout_clan(b); break;
        case CampStyle::DRY: layout_tents(b); break;
        case CampStyle::JUNGLE: layout_jungle(b); break;
        default: layout_fort(b); break;
    }
}

}

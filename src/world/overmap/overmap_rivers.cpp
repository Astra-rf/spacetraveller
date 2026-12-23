#include "world/overmap/overmap_rivers.h"

#include "world/overmap/overmap_hydrology.h"
#include "world/overmap/overmap_noise.h"
#include "world/overmap/overmap_terrain.h"

#include <algorithm>
#include <iterator>
#include <limits>

namespace overmap {

namespace {

constexpr double INF = std::numeric_limits<double>::infinity();
constexpr double PI = TAU / 2;

namespace BED {
constexpr int smooth = 6;
constexpr double join_gradient = 0.0015;
}
namespace STRATA {
constexpr double scale = 1800, cover = 0.35, cover_full = 0.45, step = 0.015, sharpness = 6;
}
constexpr double RAPIDS_GRADIENT = 0.0012;
namespace FALLS {
constexpr double gradient = 0.004, contrast = 2.5, min_drop_m = 8;
}
constexpr double SPRING_CHANCE = 0.3;
namespace MOUTHS {
constexpr double min_km2 = 40;
constexpr int sea_radius = 8;
}
namespace ESTUARY {
constexpr double length = 10, per_sqrt_km2 = 0.8, flare = 8;
}
namespace DELTAS {
constexpr double min_km2 = 200, max_depth = -0.08, max_open = 0.6, apex = 15, per_sqrt_km2 = 1, reach = 1.6;
constexpr double spread = 0.7, branch_share = 0.35, height = 0.004, noise = 0.003, noise_scale = 22;
constexpr int min_branches = 2, max_branches = 4;
constexpr double min_edge = 12 + 20; // clear of the plate's border
}
namespace FORDS {
constexpr double spacing = 60, min_score = 0.4;
}
namespace OXBOWS {
constexpr double min_amp = 1.5, chance = 0.25, radius = 0.9, gap = 0.9;
}
constexpr int SQUARE = 8;
constexpr size_t SQUARES_KEPT = 6000;
// Tile-level channels: tiles here are metres, CHUNK_M to a chunk.
namespace CHANNEL {
constexpr int pieces = 4;
constexpr double wobble = 0.15, wobble_add = 0.4, wobble_max = 1.8, wobble_scale = 9;
constexpr double rim = 0.3, rim_min = 1.5, rim_max = 4;
constexpr double bank = 0.8, bank_vary = 1.3, bank_scale = 6;
constexpr double bar_bend = 0.25, bar_shift = 0.45;
constexpr double spring_pool = 3.5, stones = 0.07, white_in_stream = 0.35;
}

}

Rivers::Rivers(const Terrain& p_terrain, const Hydrology& p_hydrology) : seed(p_terrain.seed()) {
    const Hydrology& hy = p_hydrology;
    const int n = hy.w * hy.h;

    // Network and Strahler order; reverse flood order visits every cell before its parent.
    is_river.assign(n, 0);
    std::vector<uint8_t> strahler(n, 0), best(n, 0), ties(n, 0);
    std::vector<int> main(n, -1);
    for (int i = 0; i < n; i++) {
        is_river[i] = hy.in_zone[i] && !hy.sea[i] && hy.acc[i] * Hydrology::CELL_KM2 >= RIVER::min_km2;
    }
    for (int k = hy.count - 1; k >= 0; k--) {
        const int i = hy.order[k];
        if (!is_river[i]) continue;
        strahler[i] = best[i] == 0 ? 1 : best[i] + (ties[i] >= 2 ? 1 : 0);
        const int p = hy.parent[i];
        if (p < 0 || hy.sea[p]) continue;
        if (strahler[i] > best[p]) {
            best[p] = strahler[i];
            ties[p] = 1;
        } else if (strahler[i] == best[p]) {
            ties[p]++;
        }
        if (main[p] < 0 || hy.acc[i] > hy.acc[main[p]]) main[p] = i;
    }

    // Streams run from each source down the bigger branch, to the sea or the stream they join.
    struct Stream {
        std::vector<int> cells;
        bool sea;
        int end;
    };
    std::vector<Stream> streams;
    for (int s = 0; s < n; s++) {
        if (!is_river[s] || main[s] >= 0) continue;
        Stream st;
        for (int i = s;;) {
            st.cells.push_back(i);
            const int p = hy.parent[i];
            if (p < 0 || hy.sea[p]) {
                st.sea = true;
                st.end = p;
                break;
            }
            if (main[p] != i) {
                st.sea = false;
                st.end = p;
                break;
            }
            i = p;
        }
        streams.push_back(std::move(st));
    }
    // Bigger streams first, so a tributary can join the finished curve of its river.
    std::stable_sort(streams.begin(), streams.end(), [&](const Stream& a, const Stream& b) {
        return hy.acc[a.cells.back()] > hy.acc[b.cells.back()];
    });

    struct Raw {
        double x, y, width, bed, km2, flat, fall_m;
        uint8_t order, feature;
        int next;
    };
    std::vector<Raw> raw;
    auto append = [&](const Curve& c) {
        const int start = static_cast<int>(raw.size()), len = c.size();
        for (int k = 0; k < len; k++) {
            raw.push_back({c.x[k], c.y[k], c.width[k], c.bed[k], c.km2[k], c.flat[k], c.fall_m[k],
                static_cast<uint8_t>(round_int(c.order[k])), c.feat[k], k < len - 1 ? start + k + 1 : -1});
        }
        return std::pair<int, int>(start, static_cast<int>(raw.size()));
    };
    const double wander = RIVER::wander * Hydrology::CELL * 2;
    auto node_x = [&](int i) { return hy.cell_x(i) + wander * fbm(seed, hy.cell_x(i), hy.cell_y(i), RIVER::wander_scale, 2, 96); };
    auto node_y = [&](int i) {
        return hy.cell_y(i) + wander * fbm(seed, hy.cell_x(i) + 3700, hy.cell_y(i) - 5100, RIVER::wander_scale, 2, 97);
    };

    std::vector<int> stream_of(n, -1);
    std::vector<std::pair<int, int>> range;
    for (int id = 0; id < static_cast<int>(streams.size()); id++) {
        const Stream& st = streams[id];
        std::vector<CurvePoint> pts;
        for (int i : st.cells) {
            pts.push_back({node_x(i), node_y(i), hy.acc[i] * Hydrology::CELL_KM2, hy.filled[i], static_cast<double>(strahler[i]), 0, 0});
        }
        const CurvePoint last = pts.back();
        double end_bed = 0;
        if (st.sea) {
            pts.push_back({hy.cell_x(st.end), hy.cell_y(st.end), last[2], 0, last[4], 0, 0});
        } else {
            // Join the receiving stream at its curve point nearest the confluence cell.
            const auto [a, b] = range[stream_of[st.end]];
            const double jx = node_x(st.end), jy = node_y(st.end);
            auto d2 = [&](int q) {
                const double dx = raw[q].x - jx, dy = raw[q].y - jy;
                return dx * dx + dy * dy;
            };
            int k = a;
            for (int q = a; q < b; q++) {
                if (d2(q) < d2(k)) k = q;
            }
            end_bed = raw[k].bed;
            pts.push_back({raw[k].x, raw[k].y, last[2], std::min(raw[k].bed, last[3]), last[4], 0, 0});
        }
        Curve c = build_curve(pts, seed, id);
        river_bed(c, p_terrain, hy, end_bed);
        tag_rapids_and_falls(c);
        add_spring(c, id);
        const std::vector<Curve> branches = st.sea ? shape_mouth(c, p_terrain, hy, st.end, id) : std::vector<Curve>();
        place_fords(c, id);
        find_oxbows(c, id);
        range.push_back(append(c));
        for (const Curve& b : branches) append(b);
        for (int i : st.cells) stream_of[i] = id;
    }

    points.reserve(raw.size());
    for (const Raw& r : raw) {
        if (r.feature == FEATURE_FORD) ford_points.emplace_back(static_cast<float>(r.x), static_cast<float>(r.y));
        points.push_back({static_cast<float>(r.x), static_cast<float>(r.y), static_cast<float>(r.width), static_cast<float>(r.bed),
            static_cast<float>(r.km2), static_cast<float>(r.flat), static_cast<float>(r.fall_m), r.order, r.feature, r.next, 0, 0});
    }
    // Buckets keep how far their points' valleys (reach) and floodplains (near) extend.
    for (int k = 0; k < static_cast<int>(points.size()); k++) {
        Point& p = points[k];
        const int64_t bx = static_cast<int64_t>(std::floor(raw[k].x / RIVER::bucket));
        const int64_t by = static_cast<int64_t>(std::floor(raw[k].y / RIVER::bucket));
        Bucket& b = buckets[bucket_key(bx, by)];
        if (b.points.empty()) {
            b.x0 = static_cast<double>(bx * RIVER::bucket);
            b.y0 = static_cast<double>(by * RIVER::bucket);
        }
        const double half = raw[k].width / CHUNK_M / 2, plain = floodplain_width(raw[k].width, raw[k].flat);
        const double reach = half + plain + RIVER::valley_reach, near = half + plain + RIVER::near_pad;
        p.plain = floodplain_width(p.width, p.flat);
        const double reach_out = p.width / CHUNK_M / 2 + p.plain + RIVER::valley_reach + 1e-6;
        p.reach2 = reach_out * reach_out;
        // sparse: every far_stride-th point and both ends of every curve, for the outer valley walls
        const bool end = p.next != k + 1 || (k > 0 && points[k - 1].next != k);
        b.points.push_back(k);
        if (k % RIVER::far_stride == 0 || end) b.sparse.push_back(k);
        b.reach = std::max(b.reach, reach);
        b.near = std::max(b.near, near);
        max_half = std::max(max_half, half);
        max_reach = std::max(max_reach, reach);
    }
}

// The bed is the lowest smoothed ground seen so far walking downstream. Layered rock turns it
// into a staircase of ledges, and a tributary steepens over its last stretch to meet its river.
void Rivers::river_bed(Curve& c, const Terrain& p_terrain, const Hydrology& p_hydrology, double p_end_bed) const {
    const int n = c.size();
    std::vector<double> raw;
    for (int k = 0; k < n; k += 2) raw.push_back(p_terrain.elevation_at(c.x[k], c.y[k]) + p_hydrology.erosion_at(c.x[k], c.y[k]));
    const int raw_n = static_cast<int>(raw.size());
    c.raw_ground.resize(n);
    for (int k = 0; k < n; k++) c.raw_ground[k] = raw[std::min(raw_n - 1, k >> 1)];
    std::vector<double> g(n);
    for (int q = 0; q < raw_n; q++) {
        double sum = 0;
        int count = 0;
        for (int j = std::max(0, q - BED::smooth); j <= std::min(raw_n - 1, q + BED::smooth); j++) {
            sum += raw[j];
            count++;
        }
        g[2 * q] = sum / count;
    }
    if ((n - 1) % 2) g[n - 1] = g[n - 2];
    for (int k = 1; k < n - 1; k += 2) g[k] = (g[k - 1] + g[k + 1]) / 2;
    for (int k = 0; k < n; k++) g[k] = strata(c.x[k], c.y[k], g[k]);

    std::vector<double>& bed = c.bed;
    bed[0] = g[0];
    for (int k = 1; k < n; k++) bed[k] = std::min(bed[k - 1], g[k]);
    if (bed[n - 1] > p_end_bed) {
        const double drop = bed[n - 1] - p_end_bed;
        const int m = std::min(n - 1, round_int(drop / BED::join_gradient / RIVER::step));
        const int from = n - 1 - m;
        for (int k = from; k < n; k++) {
            bed[k] = std::min(bed[k], bed[from] + (p_end_bed - bed[from]) * (k - from) / std::max(1, m));
        }
    }

    // Gradients per chunk over 1 and 16 chunks, ignoring the bed below sea level at the mouth.
    auto b = [&](int k) { return std::max(bed[std::clamp(k, 0, n - 1)], RIVER::min_bed); };
    auto grad = [&](int k, int a) {
        const int i = std::max(0, k - a), j = std::min(n - 1, k + a);
        return j > i ? (b(i) - b(j)) / ((j - i) * RIVER::step) : 0.0;
    };
    c.grad1.resize(n);
    c.grad8.resize(n);
    for (int k = 0; k < n; k++) {
        c.grad1[k] = grad(k, 1);
        c.grad8[k] = grad(k, 16);
        c.flat[k] = 1 - smooth_range(RIVER::flat_slope, RIVER::steep_slope, c.grad8[k]);
    }
}

double Rivers::strata(double x, double y, double e) const {
    if (e <= 0) return e;
    const double layered = smooth_range(STRATA::cover, STRATA::cover_full, fbm(seed, x, y, STRATA::scale, 2, 99));
    if (layered <= 0) return e;
    const double t = e / STRATA::step, base = std::floor(t);
    const double stepped = STRATA::step * (base + std::pow(t - base, STRATA::sharpness));
    return e + (stepped - e) * layered;
}

// Rapids where the bed is steep over 16 chunks; a waterfall where it drops sharply within one
// chunk compared with its surroundings, by at least FALLS::min_drop_m in all.
void Rivers::tag_rapids_and_falls(Curve& c) const {
    const int n = c.size();
    for (int k = 0; k < n; k++) {
        if (c.grad1[k] >= FALLS::gradient && c.grad1[k] >= FALLS::contrast * c.grad8[k]) {
            c.feat[k] = FEATURE_WATERFALL;
        } else if (c.grad8[k] >= RAPIDS_GRADIENT) {
            c.feat[k] = FEATURE_RAPIDS;
        }
    }
    for (int k = 0; k < n; k++) {
        if (c.feat[k] != FEATURE_WATERFALL) continue;
        int end = k;
        while (end + 1 < n && c.feat[end + 1] == FEATURE_WATERFALL) end++;
        const double drop = (std::max(c.bed[std::max(0, k - 2)], RIVER::min_bed) - std::max(c.bed[std::min(n - 1, end + 2)], RIVER::min_bed)) *
            METERS_PER_UNIT;
        for (int q = k; q <= end; q++) {
            if (drop >= FALLS::min_drop_m) {
                c.fall_m[q] = drop;
            } else {
                c.feat[q] = FEATURE_RAPIDS;
            }
        }
        k = end;
    }
}

void Rivers::add_spring(Curve& c, int p_id) const {
    if (c.raw_ground[0] <= 0 || unit(seed, STREAM_RIVER, p_id, 3) >= SPRING_CHANCE) return;
    c.feat[0] = FEATURE_SPRING;
    if (c.size() > 1) c.feat[1] = FEATURE_SPRING;
}

// Big rivers get a shaped mouth: a delta on a shallow, sheltered coast, else an estuary.
// Returns the delta's extra branches.
std::vector<Curve> Rivers::shape_mouth(Curve& c, const Terrain& p_terrain, const Hydrology& p_hydrology, int p_sea_cell, int p_id) {
    const Hydrology& hy = p_hydrology;
    const int n = c.size();
    const double km2 = c.km2[n - 1];
    if (km2 < MOUTHS::min_km2) return {};
    int coast = n - 1;
    for (int k = 0; k < n; k++) {
        if (c.raw_ground[k] <= 0) {
            coast = k;
            break;
        }
    }
    const int sx = p_sea_cell % hy.w, sy = p_sea_cell / hy.w, r = MOUTHS::sea_radius;
    double depth = 0;
    int depth_count = 0, sea_cells = 0, cells = 0;
    for (int dy = -r; dy <= r; dy++) {
        for (int dx = -r; dx <= r; dx++) {
            const int x = sx + dx, y = sy + dy;
            const double d = std::hypot(dx, dy);
            if (d > r || x < 0 || y < 0 || x >= hy.w || y >= hy.h) continue;
            const int i = y * hy.w + x;
            cells++;
            if (!hy.sea[i]) continue;
            sea_cells++;
            if (d <= r / 2.0 && hy.in_zone[i]) {
                depth += hy.base[i];
                depth_count++;
            }
        }
    }
    depth /= depth_count ? depth_count : 1;
    const double open = static_cast<double>(sea_cells) / cells;
    if (km2 >= DELTAS::min_km2 && depth >= DELTAS::max_depth && open <= DELTAS::max_open) {
        std::vector<Curve> branches;
        if (build_delta(c, p_terrain, coast, p_id, branches)) return branches;
    }
    build_estuary(c, coast, km2);
    return {};
}

void Rivers::build_estuary(Curve& c, int p_coast, double p_km2) {
    const int n = c.size(), len = round_int((ESTUARY::length + ESTUARY::per_sqrt_km2 * std::sqrt(p_km2)) / RIVER::step);
    const int start = std::max(0, p_coast - len);
    const double bed0 = c.bed[start];
    for (int k = start; k < n; k++) {
        const double t = std::min(1.0, static_cast<double>(k - start) / std::max(1, p_coast - start));
        c.width[k] *= 1 + (ESTUARY::flare - 1) * t * t;
        c.bed[k] = std::min(c.bed[k], bed0 + (RIVER::min_bed - bed0) * t);
        c.feat[k] = FEATURE_ESTUARY;
        c.fall_m[k] = 0;
    }
    mouths.push_back({false, c.x[p_coast], c.y[p_coast], 0, 0, 0, 0, 0, 0, p_km2});
}

// Branches fan out from an apex upstream of the coast over new land built out into the sea.
// Refused if the fan would come near the plate's border.
bool Rivers::build_delta(Curve& c, const Terrain& p_terrain, int p_coast, int p_id, std::vector<Curve>& r_branches) {
    const int n = c.size();
    const double km2 = c.km2[n - 1];
    const int a = std::max(0, p_coast - round_int((DELTAS::apex + DELTAS::per_sqrt_km2 * std::sqrt(km2)) / RIVER::step));
    const double ax = c.x[a], ay = c.y[a];
    double ux = c.x[n - 1] - ax, uy = c.y[n - 1] - ay;
    double ul = std::hypot(ux, uy);
    if (ul == 0) ul = 1;
    ux /= ul;
    uy /= ul;
    const double r = std::hypot(c.x[p_coast] - ax, c.y[p_coast] - ay) * DELTAS::reach;
    for (double ang : {-DELTAS::spread, 0.0, DELTAS::spread}) {
        const double x = ax + (ux * std::cos(ang) - uy * std::sin(ang)) * r * 1.2;
        const double y = ay + (ux * std::sin(ang) + uy * std::cos(ang)) * r * 1.2;
        if (p_terrain.edge_at(x, y) < DELTAS::min_edge) return false;
    }
    const int count = DELTAS::min_branches +
        static_cast<int>(std::floor(unit(seed, STREAM_RIVER, p_id, 4) * (DELTAS::max_branches - DELTAS::min_branches + 1)));
    for (int j = 0; j < count; j++) {
        const double ang = -DELTAS::spread + 2 * DELTAS::spread * (j + 0.5) / count + (unit(seed, STREAM_RIVER, p_id, 5, j) - 0.5) * 0.25;
        const double dx = ux * std::cos(ang) - uy * std::sin(ang), dy = ux * std::sin(ang) + uy * std::cos(ang);
        const double len = r * (0.95 + 0.2 * unit(seed, STREAM_RIVER, p_id, 6, j));
        const double wobble = (unit(seed, STREAM_RIVER, p_id, 7, j) - 0.5) * 0.3 * len;
        std::vector<CurvePoint> pts;
        for (int q = 0; q <= 4; q++) {
            const double t = q / 4.0, side = wobble * std::sin(PI * t);
            pts.push_back({ax + dx * len * t - dy * side, ay + dy * len * t + dx * side, km2 * DELTAS::branch_share,
                c.bed[a] + (-0.002 - c.bed[a]) * t, c.order[a], 0, 0});
        }
        r_branches.push_back(build_curve(pts, seed, 100000 + p_id * 8 + j));
    }
    mouths.push_back({true, c.x[p_coast], c.y[p_coast], ax, ay, ux, uy, r, DELTAS::spread * 1.25, km2});
    return true;
}

// Height of a delta's built-up land at a chunk, with how far inside the fan it is (r_fan).
double Rivers::delta_land(const Mouth& m, double x, double y, double& r_fan) const {
    const double dx = x - m.ax, dy = y - m.ay, r = std::hypot(dx, dy);
    r_fan = 0;
    if (r >= m.r) return -INF;
    const double ang = r < 1e-6 ? 0 : std::acos(std::clamp((dx * m.ux + dy * m.uy) / r, -1.0, 1.0));
    if (ang >= m.spread) return -INF;
    const double rr = r / m.r, aa = ang / m.spread;
    r_fan = (1 - rr * rr) * (1 - aa * aa);
    return DELTAS::height * r_fan + DELTAS::noise * (fbm(seed, x, y, DELTAS::noise_scale, 3, 100) - 0.15);
}

// About one ford per FORDS::spacing chunks of river: the straightest, gentlest spot in each stretch.
void Rivers::place_fords(Curve& c, int p_id) const {
    const int n = c.size(), window = round_int(FORDS::spacing / RIVER::step);
    for (int a = 0; a < n; a += window) {
        int found = -1;
        double best = FORDS::min_score;
        for (int k = std::max(1, a); k < std::min(n - 1, a + window); k++) {
            if (c.width[k] < RIVER::river_width || c.feat[k - 1] || c.feat[k] || c.feat[k + 1] || c.bed[k] <= RIVER::min_bed) continue;
            const double score = (1 - std::abs(c.swing[k])) * c.flat[k] * (0.7 + 0.3 * unit(seed, STREAM_RIVER, p_id, k, 8));
            if (score > best) {
                best = score;
                found = k;
            }
        }
        if (found < 0) continue;
        for (int q = found - 1; q <= found + 1; q++) c.feat[q] = FEATURE_FORD;
    }
}

// Crescent lakes cut off at the outside of some wide, flat bends.
void Rivers::find_oxbows(const Curve& c, int p_id) {
    const int n = c.size();
    for (int k = 2; k < n - 2; k++) {
        const double s = std::abs(c.swing[k]);
        if (s < 0.97 || s < std::abs(c.swing[k - 1]) || s < std::abs(c.swing[k + 1])) continue;
        if (c.amp[k] < OXBOWS::min_amp || c.flat[k] < 0.8 || c.feat[k] || unit(seed, STREAM_RIVER, p_id, k, 9) >= OXBOWS::chance) continue;
        double tx = c.x[k + 2] - c.x[k - 2], ty = c.y[k + 2] - c.y[k - 2];
        double tl = std::hypot(tx, ty);
        if (tl == 0) tl = 1;
        tx /= tl;
        ty /= tl;
        const double side = c.swing[k] > 0 ? 1 : -1;
        const double nx = -ty * side, ny = tx * side;
        const double r = OXBOWS::radius * c.amp[k], half = std::max(0.55, c.width[k] / CHUNK_M / 2);
        const double dist = r + half + 1.5 + c.width[k] / CHUNK_M / 2;
        oxbows.push_back({c.x[k] + nx * dist, c.y[k] + ny * dist, r, half, -nx, -ny});
    }
}

// Marks every chunk a curve passes through, chunks within half the width of wide rivers, and
// the corner chunk where a curve steps diagonally, so a river is always 4-connected.
void Rivers::mark(int p_x, int p_y, int p_size, RiverCells& r_cells) const {
    auto put = [&](int x, int y, const Point& p) {
        x -= p_x;
        y -= p_y;
        if (x < 0 || y < 0 || x >= p_size || y >= p_size) return;
        const int i = y * p_size + x;
        r_cells.width[i] = std::max(r_cells.width[i], p.width);
        r_cells.feature[i] = std::max(r_cells.feature[i], p.feature);
    };
    const double m = max_half + 1;
    const int b = RIVER::bucket;
    for (int by = static_cast<int>(std::floor((p_y - m) / b)); by <= static_cast<int>(std::floor((p_y + p_size + m) / b)); by++) {
        for (int bx = static_cast<int>(std::floor((p_x - m) / b)); bx <= static_cast<int>(std::floor((p_x + p_size + m) / b)); bx++) {
            const auto found = buckets.find(bucket_key(bx, by));
            if (found == buckets.end()) continue;
            for (int k : found->second.points) {
                const Point& p = points[k];
                const double px = p.x, py = p.y;
                const int ax = static_cast<int>(std::floor(px)), ay = static_cast<int>(std::floor(py));
                put(ax, ay, p);
                const double half = p.width / CHUNK_M / 2;
                if (half > 0.5) {
                    const int reach = static_cast<int>(std::ceil(half));
                    for (int dy = -reach; dy <= reach; dy++) {
                        for (int dx = -reach; dx <= reach; dx++) {
                            if (std::hypot(ax + dx + 0.5 - px, ay + dy + 0.5 - py) <= half) put(ax + dx, ay + dy, p);
                        }
                    }
                }
                if (p.next < 0) continue;
                const Point& q = points[p.next];
                const int qx = static_cast<int>(std::floor(q.x)), qy = static_cast<int>(std::floor(q.y));
                if (qx != ax && qy != ay) {
                    const double mx = (px + q.x) / 2, my = (py + q.y) / 2;
                    const double d1 = std::hypot(qx + 0.5 - mx, ay + 0.5 - my), d2 = std::hypot(ax + 0.5 - mx, qy + 0.5 - my);
                    if (d1 <= d2) {
                        put(qx, ay, p);
                    } else {
                        put(ax, qy, p);
                    }
                }
            }
        }
    }

    const double cos_gap = std::cos(OXBOWS::gap);
    for (const Oxbow& o : oxbows) {
        const double reach = o.r + o.half + 1;
        const int y0 = std::max(p_y, static_cast<int>(std::floor(o.y - reach)));
        const int y1 = std::min(p_y + p_size - 1, static_cast<int>(std::ceil(o.y + reach)));
        const int x0 = std::max(p_x, static_cast<int>(std::floor(o.x - reach)));
        const int x1 = std::min(p_x + p_size - 1, static_cast<int>(std::ceil(o.x + reach)));
        for (int y = y0; y <= y1; y++) {
            for (int x = x0; x <= x1; x++) {
                const double dx = x + 0.5 - o.x, dy = y + 0.5 - o.y, d = std::hypot(dx, dy);
                if (std::abs(d - o.r) > o.half || (d > 0 && (dx * o.gx + dy * o.gy) / d > cos_gap)) continue;
                r_cells.oxbow[(y - p_y) * p_size + x - p_x] = 1;
            }
        }
    }
}

// Smooths each curve between its points, then sorts every tile by its distance past the water's
// edge: deep in the middle of rivers, shallow at their rims and across streams, a muddy bank
// outside, and a gravel bar on the inside of sharp bends.
void Rivers::carve(int p_chunk_x, int p_chunk_y, std::vector<uint8_t>& r_tiles) const {
    struct Piece {
        double ax, ay, bx, by, ah, bh, bend;
        uint8_t a_feature, b_feature;
    };
    const int T = static_cast<int>(CHUNK_M);
    const double x0 = static_cast<double>(p_chunk_x) * T, y0 = static_cast<double>(p_chunk_y) * T;
    const double pad = CHANNEL::bank + CHANNEL::bank_vary + CHANNEL::wobble_max + 1;
    auto near_chunk = [&](double ax, double ay, double bx, double by, double reach) {
        return std::max(ax, bx) + reach >= x0 && std::min(ax, bx) - reach <= x0 + T &&
            std::max(ay, by) + reach >= y0 && std::min(ay, by) - reach <= y0 + T;
    };

    std::vector<Piece> pieces;
    const double m = max_half + 1;
    const int b = RIVER::bucket;
    for (int by = static_cast<int>(std::floor((p_chunk_y - m) / b)); by <= static_cast<int>(std::floor((p_chunk_y + 1 + m) / b)); by++) {
        for (int bx = static_cast<int>(std::floor((p_chunk_x - m) / b)); bx <= static_cast<int>(std::floor((p_chunk_x + 1 + m) / b)); bx++) {
            const auto found = buckets.find(bucket_key(bx, by));
            if (found == buckets.end()) continue;
            for (int k : found->second.points) {
                const Point& p = points[k];
                if (p.next < 0) continue;
                const Point& q = points[p.next];
                const double ph = p.width / 2, qh = q.width / 2;
                if (!near_chunk(p.x * T, p.y * T, q.x * T, q.y * T, std::max(ph, qh) + pad + RIVER::step * T)) continue;
                const bool head = k == 0 || points[k - 1].next != k;
                const Point& o = head ? p : points[k - 1];
                const Point& r = q.next >= 0 ? points[q.next] : q;
                const double d1x = p.x - o.x, d1y = p.y - o.y, d2x = r.x - q.x, d2y = r.y - q.y;
                const double l1 = std::hypot(d1x, d1y), l2 = std::hypot(d2x, d2y);
                const double bend = l1 > 0 && l2 > 0 ? (d1x * d2y - d1y * d2x) / (l1 * l2) : 0;
                const double start_half = head && p.feature == FEATURE_SPRING ? std::max(ph, CHANNEL::spring_pool) : ph;
                auto at = [&](double t, double& r_x, double& r_y) {
                    const double t2 = t * t, t3 = t2 * t;
                    const double w0 = -0.5 * t3 + t2 - 0.5 * t, w1 = 1.5 * t3 - 2.5 * t2 + 1, w2 = -1.5 * t3 + 2 * t2 + 0.5 * t, w3 = 0.5 * t3 - 0.5 * t2;
                    r_x = (o.x * w0 + p.x * w1 + q.x * w2 + r.x * w3) * T;
                    r_y = (o.y * w0 + p.y * w1 + q.y * w2 + r.y * w3) * T;
                };
                double ax, ay;
                at(0, ax, ay);
                for (int i = 1; i <= CHANNEL::pieces; i++) {
                    const double t0 = static_cast<double>(i - 1) / CHANNEL::pieces, t1 = static_cast<double>(i) / CHANNEL::pieces;
                    double bx2, by2;
                    at(t1, bx2, by2);
                    const double ah = start_half + (qh - start_half) * t0, bh = start_half + (qh - start_half) * t1;
                    if (near_chunk(ax, ay, bx2, by2, std::max(ah, bh) + pad)) {
                        pieces.push_back({ax, ay, bx2, by2, ah, bh, bend, t0 < 0.5 ? p.feature : q.feature, t1 <= 0.5 ? p.feature : q.feature});
                    }
                    ax = bx2;
                    ay = by2;
                }
            }
        }
    }
    std::vector<const Oxbow*> lakes;
    for (const Oxbow& o : oxbows) {
        const double reach = (o.r + o.half) * T + pad;
        if (near_chunk(o.x * T, o.y * T, o.x * T, o.y * T, reach)) lakes.push_back(&o);
    }
    r_tiles.clear();
    if (pieces.empty() && lakes.empty()) return;

    const double cos_gap = std::cos(OXBOWS::gap);
    r_tiles.assign(T * T, CHANNEL_NONE);
    bool wet = false;
    for (int ty = 0; ty < T; ty++) {
        for (int tx = 0; tx < T; tx++) {
            const double wx = x0 + tx + 0.5, wy = y0 + ty + 0.5;
            double best = INF, half = 0;
            uint8_t feature = FEATURE_NONE;
            bool bar = false;
            for (const Piece& c : pieces) {
                const double dx = c.bx - c.ax, dy = c.by - c.ay, len2 = dx * dx + dy * dy;
                const double t = len2 > 0 ? std::clamp(((wx - c.ax) * dx + (wy - c.ay) * dy) / len2, 0.0, 1.0) : 0;
                const double h = c.ah + (c.bh - c.ah) * t;
                double e = std::hypot(wx - c.ax - dx * t, wy - c.ay - dy * t) - h;
                const bool inside = std::abs(c.bend) >= CHANNEL::bar_bend && c.bend * (dx * (wy - c.ay) - dy * (wx - c.ax)) > 0;
                if (inside) e += CHANNEL::bar_shift * h * std::abs(c.bend);
                if (e < best) {
                    best = e;
                    half = h;
                    feature = t < 0.5 ? c.a_feature : c.b_feature;
                    bar = inside;
                }
            }
            for (const Oxbow* o : lakes) {
                const double dx = wx - o->x * T, dy = wy - o->y * T, d = std::hypot(dx, dy);
                if (d > 0 && (dx * o->gx + dy * o->gy) / d > cos_gap) continue;
                const double e = std::abs(d - o->r * T) - o->half * T;
                if (e < best) {
                    best = e;
                    half = o->half * T;
                    feature = FEATURE_NONE;
                    bar = false;
                }
            }
            if (best == INF) continue;
            best += simplex2(seed, wx / CHANNEL::wobble_scale, wy / CHANNEL::wobble_scale, 160) *
                std::min(CHANNEL::wobble_max, CHANNEL::wobble * half + CHANNEL::wobble_add);
            const double roll = unit(seed, STREAM_RIVER, static_cast<int64_t>(std::floor(wx)), static_cast<int64_t>(std::floor(wy)), 11);
            uint8_t tile = CHANNEL_NONE;
            if (best < 0) {
                const bool river = half * 2 >= RIVER::river_width;
                const bool middle = best < -std::clamp(half * CHANNEL::rim, CHANNEL::rim_min, CHANNEL::rim_max);
                if (feature == FEATURE_WATERFALL) {
                    tile = roll < CHANNEL::stones * 2 ? CHANNEL_STONE : CHANNEL_WHITE;
                } else if (feature == FEATURE_RAPIDS) {
                    tile = roll < CHANNEL::stones ? CHANNEL_STONE
                        : (river ? middle : best < -1 && roll < CHANNEL::white_in_stream) ? CHANNEL_WHITE : CHANNEL_SHALLOW;
                } else {
                    tile = river && middle && feature != FEATURE_FORD ? CHANNEL_DEEP : CHANNEL_SHALLOW;
                }
            } else if (best < CHANNEL::bank + CHANNEL::bank_vary * simplex2(seed, wx / CHANNEL::bank_scale, wy / CHANNEL::bank_scale, 161)) {
                tile = bar ? CHANNEL_BAR : CHANNEL_BANK;
            }
            if (tile == CHANNEL_NONE) continue;
            r_tiles[ty * T + tx] = tile;
            wet = true;
        }
    }
    if (!wet) r_tiles.clear();
}

const std::vector<Rivers::Square>& Rivers::Sampler::square_at(double cx, double cy) {
    const int64_t gx = static_cast<int64_t>(std::floor(cx / SQUARE)), gy = static_cast<int64_t>(std::floor(cy / SQUARE));
    const int64_t key = bucket_key(gx, gy);
    if (const auto found = squares.find(key); found != squares.end()) return found->second;
    if (squares.size() >= SQUARES_KEPT) squares.clear();
    const auto it = squares.try_emplace(key).first;
    const double r = rivers.max_reach, x0 = static_cast<double>(gx * SQUARE), y0 = static_cast<double>(gy * SQUARE);
    const double x1 = x0 + SQUARE, y1 = y0 + SQUARE;
    auto reaches = [&](int k) {
        const Point& p = rivers.points[k];
        const double dx = std::max({x0 - p.x, 0.0, p.x - x1}), dy = std::max({y0 - p.y, 0.0, p.y - y1});
        return dx * dx + dy * dy <= p.reach2;
    };
    const int b = RIVER::bucket;
    for (int by = static_cast<int>(std::floor((y0 - r) / b)); by <= static_cast<int>(std::floor((y1 + r) / b)); by++) {
        for (int bx = static_cast<int>(std::floor((x0 - r) / b)); bx <= static_cast<int>(std::floor((x1 + r) / b)); bx++) {
            const auto found = rivers.buckets.find(bucket_key(bx, by));
            if (found == rivers.buckets.end()) continue;
            const Bucket& bucket = found->second;
            Square square{bucket.x0, bucket.y0, bucket.near, bucket.reach, {}, {}};
            std::copy_if(bucket.points.begin(), bucket.points.end(), std::back_inserter(square.points), reaches);
            std::copy_if(bucket.sparse.begin(), bucket.sparse.end(), std::back_inserter(square.sparse), reaches);
            if (!square.points.empty() || !square.sparse.empty()) it->second.push_back(std::move(square));
        }
    }
    return it->second;
}

// Within the banks the ground drops to the bed; across the floodplain it rises slowly, then by
// bank_slope and wall_slope up the valley sides until it meets the untouched ground. Carving
// only lowers, taking the lowest over every point in reach.
RiverSample Rivers::Sampler::sample(double x, double y, double e) {
    const double cx = x + 0.5, cy = y + 0.5;
    RiverSample s{e, INF, 0, 0, INF};
    for (const Mouth& m : rivers.mouths) {
        s.mouth = std::min(s.mouth, std::hypot(m.x - cx, m.y - cy));
        if (!m.delta) continue;
        double fan;
        const double land = rivers.delta_land(m, cx, cy, fan);
        if (fan > s.delta) s.delta = fan;
        if (land > e) e = land;
    }
    double out = e, nearest_bank = INF;
    int nearest = -1;
    const std::vector<Square>& around = square_at(cx, cy);
    // Every point near the channel and floodplain first, then every far_stride-th for the walls.
    for (int pass = 0; pass < 2; pass++) {
        for (const Square& sq : around) {
            const double limit = pass ? sq.reach : sq.near;
            if (std::max(sq.x0 - cx, cx - sq.x0 - RIVER::bucket) > limit || std::max(sq.y0 - cy, cy - sq.y0 - RIVER::bucket) > limit) continue;
            for (int k : pass ? sq.sparse : sq.points) {
                const Point& p = rivers.points[k];
                const double dx = p.x - cx, dy = p.y - cy;
                if (dx * dx + dy * dy > p.reach2) continue;
                const double d = std::hypot(dx, dy), half = p.width / CHUNK_M / 2, bank = std::max(0.0, d - half);
                const double plain = p.plain, reach = half + plain + RIVER::valley_reach;
                if (d >= reach) continue;
                if (bank < nearest_bank) {
                    nearest_bank = bank;
                    nearest = k;
                }
                if (bank < plain || bank == 0) s.flood = std::max(s.flood, plain > 0 ? 1 - bank / plain : 1);
                const double side = std::max(0.0, bank - plain);
                const double target = std::max(static_cast<double>(p.bed), RIVER::min_bed) + FLOODPLAIN::rise * std::min(bank, plain) +
                    RIVER::bank_slope * std::min(side, RIVER::wall_from) + RIVER::wall_slope * std::max(0.0, side - RIVER::wall_from);
                if (target >= e) continue;
                const double fade = 1 - smooth_range(reach - RIVER::wall_fade, reach, d);
                out = std::min(out, e + (target - e) * fade);
            }
        }
    }
    s.e = out;
    if (nearest >= 0) s.hand = out - std::max(static_cast<double>(rivers.points[nearest].bed), RIVER::min_bed);
    return s;
}

}

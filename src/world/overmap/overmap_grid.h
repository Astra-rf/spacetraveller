#ifndef SPACETRAVELLER_OVERMAP_GRID_H
#define SPACETRAVELLER_OVERMAP_GRID_H

#include "world/overmap/overmap_noise.h"
#include "world/overmap/overmap_types.h"

#include <cmath>
#include <cstdlib>
#include <vector>

namespace overmap {

// Visits every chunk of a line whose chunks share sides.
template <typename Visit>
void trace_line(int x0, int y0, int x1, int y1, Visit visit) {
    int x = x0, y = y0;
    const int dx = std::abs(x1 - x0), dy = std::abs(y1 - y0);
    const int sx = x1 >= x0 ? 1 : -1, sy = y1 >= y0 ? 1 : -1;
    int err = dx - dy;
    for (;;) {
        visit(x, y);
        if (x == x1 && y == y1) break;
        const int e2 = 2 * err;
        int nx = x, ny = y;
        if (e2 > -dy) {
            err -= dy;
            nx += sx;
        }
        if (e2 < dx) {
            err += dx;
            ny += sy;
        }
        if (nx != x && ny != y) visit(x, ny);
        x = nx;
        y = ny;
    }
}

// A square of chunk types; outside it reads as NONE and writes are dropped.
class Grid {
public:
    int size;
    std::vector<Type> c;

    explicit Grid(int p_size) : size(p_size), c(static_cast<size_t>(p_size) * p_size, Type::NONE) {}

    bool inside(int x, int y) const { return x >= 0 && y >= 0 && x < size && y < size; }
    Type get(int x, int y) const { return inside(x, y) ? c[y * size + x] : Type::NONE; }
    void set(int x, int y, Type v) {
        if (inside(x, y)) c[y * size + x] = v;
    }

    // A 4-connected line; ok(x, y) decides each chunk, and may draw it itself and return false.
    template <typename Ok>
    void line(int x0, int y0, int x1, int y1, Type v, Ok ok) {
        trace_line(x0, y0, x1, y1, [&](int x, int y) {
            if (ok(x, y)) set(x, y, v);
        });
    }

    void line(int x0, int y0, int x1, int y1, Type v) {
        line(x0, y0, x1, y1, v, [](int, int) { return true; });
    }

    // A closed curve around (cx, cy) from angle a0 to a1, radius_at(angle) chunks out.
    template <typename Radius, typename Ok>
    void radial(double cx, double cy, double a0, double a1, Radius radius_at, Type v, Ok ok) {
        const double span = std::abs(a1 - a0), mid = (a0 + a1) / 2;
        const double max_r = std::max({radius_at(a0), radius_at(mid), radius_at(a1)});
        const int steps = std::max(1, static_cast<int>(std::ceil(span * max_r * 2)));
        int px = round_int(cx + std::cos(a0) * radius_at(a0)), py = round_int(cy + std::sin(a0) * radius_at(a0));
        for (int i = 1; i <= steps; i++) {
            const double a = a0 + (a1 - a0) * i / steps, r = radius_at(a);
            const int x = round_int(cx + std::cos(a) * r), y = round_int(cy + std::sin(a) * r);
            line(px, py, x, y, v, ok);
            px = x;
            py = y;
        }
    }
};

}

#endif

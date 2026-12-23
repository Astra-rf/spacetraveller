#ifndef SPACETRAVELLER_OVERMAP_RIVERS_H
#define SPACETRAVELLER_OVERMAP_RIVERS_H

#include "world/overmap/overmap_curve.h"

#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>

// Rivers at chunk resolution, built once per seed from the coarse drainage: the network, curves,
// beds, rapids, waterfalls, springs, estuaries, deltas, fords and oxbow lakes, and the valleys
// they carve.
namespace overmap {

class Hydrology;
class Terrain;

struct RiverSample {
    double e;     // ground with delta land built up and valleys carved
    double hand;  // height above the nearest river's bed, infinity far from rivers
    double flood; // 1 in a channel, falling to 0 across its floodplain
    double delta; // 1 at a delta's apex, falling to 0 at the edge of its fan
    double mouth; // chunks to the nearest river mouth
};

// One square of chunks: the widest channel over each chunk, its highest-ranked feature and oxbow lakes.
struct RiverCells {
    std::vector<float> width;
    std::vector<uint8_t> feature, oxbow;

    explicit RiverCells(int p_size) :
            width(p_size * p_size, 0), feature(p_size * p_size, FEATURE_NONE), oxbow(p_size * p_size, 0) {}
};

// What one tile beside or in a channel is.
enum ChannelTile : uint8_t {
    CHANNEL_NONE,
    CHANNEL_BANK,
    CHANNEL_BAR,
    CHANNEL_SHALLOW,
    CHANNEL_DEEP,
    CHANNEL_WHITE,
    CHANNEL_STONE,
};

class Rivers {
public:
    Rivers(const Terrain& p_terrain, const Hydrology& p_hydrology);

    void mark(int p_x, int p_y, int p_size, RiverCells& r_cells) const;
    // The channel tiles of one chunk, row-major with CHUNK_M (one tile a metre) a side; empty when dry.
    void carve(int p_chunk_x, int p_chunk_y, std::vector<uint8_t>& r_tiles) const;
    // Coarse drainage cells that carry a watercourse.
    const std::vector<uint8_t>& river_cells() const { return is_river; }
    // Where every ford is, in world chunks.
    const std::vector<std::pair<double, double>>& fords() const { return ford_points; }

    class Sampler;

private:
    struct Point {
        float x, y, width, bed, km2, flat, fall_m;
        uint8_t order, feature;
        int next;
        double plain, reach2;
    };
    struct Bucket {
        double x0 = 0, y0 = 0, reach = 0, near = 0;
        std::vector<int> points, sparse;
    };
    struct Mouth {
        bool delta;
        double x, y, ax, ay, ux, uy, r, spread, km2;
    };
    struct Oxbow {
        double x, y, r, half, gx, gy;
    };
    // A bucket's points whose valleys reach one 8 x 8 square of chunks.
    struct Square {
        double x0, y0, near, reach;
        std::vector<int> points, sparse;
    };

    uint32_t seed;
    std::vector<uint8_t> is_river;
    std::vector<std::pair<double, double>> ford_points;
    std::vector<Point> points;
    std::unordered_map<int64_t, Bucket> buckets;
    std::vector<Mouth> mouths;
    std::vector<Oxbow> oxbows;
    double max_half = 0, max_reach = 0;

    static int64_t bucket_key(int64_t bx, int64_t by) { return (bx + 32768) * 65536 + (by + 32768); }

    void river_bed(Curve& c, const Terrain& p_terrain, const Hydrology& p_hydrology, double p_end_bed) const;
    double strata(double x, double y, double e) const;
    void tag_rapids_and_falls(Curve& c) const;
    void add_spring(Curve& c, int p_id) const;
    std::vector<Curve> shape_mouth(Curve& c, const Terrain& p_terrain, const Hydrology& p_hydrology, int p_sea_cell, int p_id);
    void build_estuary(Curve& c, int p_coast, double p_km2);
    bool build_delta(Curve& c, const Terrain& p_terrain, int p_coast, int p_id, std::vector<Curve>& r_branches);
    void place_fords(Curve& c, int p_id) const;
    void find_oxbows(const Curve& c, int p_id);
    void index_points();
    double delta_land(const Mouth& m, double x, double y, double& r_fan) const;
};

// Samples river-carved ground, keeping which points reach each square while one region is built.
class Rivers::Sampler {
public:
    explicit Sampler(const Rivers& p_rivers) : rivers(p_rivers) {}

    RiverSample sample(double x, double y, double e);

private:
    const Rivers& rivers;
    std::unordered_map<int64_t, std::vector<Square>> squares;

    const std::vector<Square>& square_at(double cx, double cy);
};

}

#endif

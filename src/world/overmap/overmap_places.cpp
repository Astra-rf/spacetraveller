#include "world/overmap/overmap_places.h"

#include "world/overmap/overmap_camps.h"
#include "world/overmap/overmap_farms.h"
#include "world/overmap/overmap_grid.h"
#include "world/overmap/overmap_ground.h"
#include "world/overmap/overmap_roads.h"
#include "world/overmap/overmap_sites.h"
#include "world/overmap/overmap_towns.h"

#include <algorithm>
#include <cmath>

namespace overmap {

namespace {

constexpr Type STILL_WATER = Type::OCEAN;
constexpr Type RUNNING_WATER = Type::RIVER;

bool is_camp_site(const Site& p) {
    return p.type == SiteType::STRONGHOLD || p.type == SiteType::BARBARIAN;
}

// How far a settlement can reach beyond its edge, in chunks.
double reach(const Site& p) {
    return is_camp_site(p) ? CAMP_ROOM : farm_reach(p);
}

bool is_street(Type t) {
    return t == Type::ROAD || t == Type::ALLEY || t == Type::GATE || t == Type::WALL || t == Type::PLAZA || t == Type::PALACE;
}

bool is_road(Type t) {
    return t == Type::STONE_ROAD || t == Type::DIRT_ROAD || t == Type::TRAIL;
}

bool is_rural(Type t) {
    return t == Type::WHEAT_FIELD || t == Type::BARLEY_FIELD || t == Type::PLOUGHED_FIELD || t == Type::HEDGEROW || t == Type::FARMHOUSE;
}

bool is_soft(Type t) {
    return t == Type::BEACH || t == Type::MARSH || t == Type::SALT_MARSH || t == Type::MANGROVE || t == Type::MUDFLAT;
}

bool is_river(Type t) {
    return (t >= Type::RIVER && t <= Type::ESTUARY) || t == Type::OXBOW_LAKE;
}

}

Places::Places(uint32_t p_seed, Ground& p_ground, const std::vector<Site>& p_sites, RoadNetwork& p_roads, Towns& p_towns) :
        seed(p_seed),
        ground(p_ground),
        sites(p_sites),
        roads(p_roads),
        towns(p_towns) {
}

const Places::Built& Places::build(const Site& site) {
    if (auto it = built.find(&site); it != built.end()) return it->second;
    const bool camp = is_camp_site(site);
    TownPlan* plan = camp ? nullptr : &towns.plan(site);
    const int half = static_cast<int>(std::ceil((camp ? site.radius : plan->outer_r) + reach(site) + 2)), size = 2 * half + 1;
    const int ox = site.x - half, oy = site.y - half;
    Grid g(size);
    std::vector<float> height(static_cast<size_t>(size) * size), slope(height.size(), 0);
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            const RoadGround q = ground.road(x + ox, y + oy);
            height[y * size + x] = static_cast<float>(q.e);
            if (q.water != RoadWater::NONE) g.c[y * size + x] = q.water == RoadWater::SEA ? STILL_WATER : RUNNING_WATER;
        }
    }
    for (int y = 1; y < size - 1; y++) {
        for (int x = 1; x < size - 1; x++) {
            const int i = y * size + x;
            slope[i] = std::max(std::abs(height[i + 1] - height[i - 1]), std::abs(height[i + size] - height[i - size])) / 2;
        }
    }
    roads.draw(g, ox, oy, towns);
    Built b{ox, oy, size, {}, g.c};
    if (camp) {
        layout_camp(g, camp_type(seed, site, ground), site, ox, oy);
    } else {
        if (site.type == SiteType::VILLAGE) {
            layout_village(g, *plan, ox, oy);
        } else {
            layout_town(g, *plan, ox, oy);
            assign_lots(g, seed, *plan, ox, oy);
        }
        layout_farmland(g, ground, seed, *plan, ox, oy, slope);
    }
    b.c = std::move(g.c);
    return built.emplace(&site, std::move(b)).first->second;
}

// Farmland takes free land and drains marshes and mangroves. Streets, lanes and buildings also
// take beaches and mudflats, streets and camps take roads, bridges and fords take rivers, and a lane
// that meets a stream becomes a ford. Where two settlements meet, the bigger type keeps its ground.
void Places::place(Grid& g, int ox, int oy) {
    for (SiteType type : {SiteType::CITY, SiteType::TOWN, SiteType::VILLAGE, SiteType::BARBARIAN, SiteType::STRONGHOLD}) {
        for (const Site& site : sites) {
            if (site.type != type) continue;
            const double far = site.radius * 1.5 + reach(site) + 3;
            const bool camp = is_camp_site(site);
            if (site.x + far < ox || site.y + far < oy || site.x - far >= ox + g.size || site.y - far >= oy + g.size) continue;
            const Built& b = build(site);
            for (int y = std::max(oy, b.oy); y < std::min(oy + g.size, b.oy + b.size); y++) {
                for (int x = std::max(ox, b.ox); x < std::min(ox + g.size, b.ox + b.size); x++) {
                    const int k = (y - b.oy) * b.size + x - b.ox;
                    const Type v = b.c[k];
                    if (v == b.world[k]) continue;
                    Type& here = g.c[(y - oy) * g.size + x - ox];
                    if (here == Type::NONE || here == Type::MARSH || here == Type::MANGROVE || (!is_rural(v) && is_soft(here)) ||
                            ((camp || is_street(v)) && is_road(here)) || ((v == Type::BRIDGE || v == Type::FORD) && is_river(here))) {
                        here = v;
                    } else if (v == Type::DIRT_ROAD && is_river(here)) {
                        here = Type::FORD;
                    }
                }
            }
        }
    }
}

}

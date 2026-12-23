#ifndef SPACETRAVELLER_OVERMAP_SITES_H
#define SPACETRAVELLER_OVERMAP_SITES_H

#include "world/overmap/overmap_types.h"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

// Where every city, town, village, bandit stronghold and barbarian settlement stands, chosen once
// for the whole world on the coarse drainage grid: survey what each cell offers, pick the best
// cells type by type while keeping them apart, then move each site onto dry, level ground.
namespace overmap {

class Ground;
class Hydrology;
class Rivers;

// The order is part of the world's hashes.
enum class SiteType : uint8_t {
    CITY,
    TOWN,
    VILLAGE,
    STRONGHOLD,
    BARBARIAN,
    COUNT,
};

enum class Culture : uint8_t {
    NONE,
    NORTH,
    DRY,
    JUNGLE,
};

struct Site {
    SiteType type;
    std::string name;
    int x, y; // world chunks
    int radius;
    int cell, landmass;
    Culture culture;
};

class Settlements {
public:
    Settlements(uint32_t p_seed, const Hydrology& p_hydrology, const Rivers& p_rivers, Ground& p_ground,
        const std::vector<Type>& p_cell_biomes);

    const std::vector<Site>& sites() const { return list; }
    // The city nearest the middle of the world, where the player starts.
    const Site* start_site() const;

private:
    struct Survey {
        std::vector<uint8_t> land, mouth, ford, fork;
        std::vector<float> slope, fertile, river, coast, near, farmland;
        std::vector<int> landmass;
        std::vector<double> land_tiles;
    };
    struct Spot {
        bool found;
        int x, y;
    };

    uint32_t seed;
    const Hydrology& hydrology;
    Ground& ground;
    std::vector<Site> list;
    std::unordered_map<int, Spot> spots;

    Survey survey(const Rivers& p_rivers) const;
    void choose(const Survey& s, const std::vector<Type>& p_cell_biomes);
    Spot refine(int p_cell);
    double room_at(int x, int y, double r);
};

}

#endif

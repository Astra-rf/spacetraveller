#ifndef SPACETRAVELLER_OVERMAP_CLIMATE_H
#define SPACETRAVELLER_OVERMAP_CLIMATE_H

#include <array>
#include <cstdint>
#include <utility>
#include <vector>

// Temperature, rainfall and ground wetness.
namespace overmap {

class Terrain;

struct GridClimate {
    std::vector<float> temp;
    std::vector<float> precip;
    std::vector<float> runoff;
};

class PlateClimate {
public:
    explicit PlateClimate(const Terrain& p_terrain);

    // Annual mean °C at a chunk of ground height e; south_fall > 0 on slopes facing the sun.
    double temperature_at(double x, double y, double e, double south_fall) const;
    // Rainfall swept downwind over a coarse grid of w x h cells, each cell chunks wide from (x0, y0).
    GridClimate grid_climate(int x0, int y0, int w, int h, int cell, const std::vector<uint8_t>& land,
        const std::vector<float>& base) const;

private:
    struct Reach {
        double mid, up, down;
    };

    uint32_t seed;
    double ux = 1, uy = 0, wx = 0, wy = 1;
    std::vector<std::pair<double, double>> knots;
    double hot_from = 1;
    Reach all{0, 200, 200};
    Reach hot{0, 200, 200};
    double wind_x = 0, wind_y = 1;
    std::array<double, 2> bend{};

    double axis(double x, double y, double ax, double ay, int k) const;
    double regional_temp(double x, double y) const;
    double regional_humidity(double x, double y, double temp) const;
};

double potential_evaporation(double temp);
double ground_wetness(double aridity, double flow_km2, double slope, double hand);
// Box blur of radius r over a w x h grid, rows then columns, clamped at the edges.
void box_blur(std::vector<float>& a, int w, int h, int r);

}

#endif

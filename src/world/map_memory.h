#ifndef SPACETRAVELLER_MAP_MEMORY_H
#define SPACETRAVELLER_MAP_MEMORY_H

#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/vector2i.hpp>
#include <cstdint>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "world/overmap/overmap_sites.h"

namespace godot {

// What the player knows of the map: every chunk within sight of one they have stood in, and the
// settlements that reach into that ground.
class MapMemory {
public:
    static constexpr int SIGHT = 6; // chunks
    static constexpr uint8_t KNOWN = 255;

    // Learns the ground around p_chunk; true when anything new was learnt, with the regions whose
    // chunks changed in r_regions.
    bool reveal(const Vector2i& p_chunk, const std::vector<overmap::Site>& p_sites, std::vector<Vector2i>& r_regions);
    bool is_known(const Vector2i& p_chunk) const;
    // One byte per chunk of the region, row by row: KNOWN or 0.
    PackedByteArray region_mask(const Vector2i& p_region) const;
    // Indices into the overmap's settlement list.
    PackedInt32Array known_sites() const;

    Dictionary serialize() const;
    void deserialize(const Dictionary& p_data);

private:
    std::unordered_map<uint64_t, std::vector<uint8_t>> regions;
    std::unordered_set<int> sites;
    Vector2i last_centre = Vector2i(INT32_MIN, INT32_MIN);
};

}

#endif // SPACETRAVELLER_MAP_MEMORY_H

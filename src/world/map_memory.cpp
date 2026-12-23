#include "map_memory.h"

#include <godot_cpp/classes/marshalls.hpp>
#include <godot_cpp/variant/array.hpp>
#include <algorithm>
#include <cmath>
#include "core/world_coords.h"

using namespace godot;

namespace {

constexpr int REGION = WorldCoords::REGION_SIZE;

int local_index(const Vector2i& p_chunk, const Vector2i& p_region) {
    return (p_chunk.y - p_region.y * REGION) * REGION + p_chunk.x - p_region.x * REGION;
}

}

bool MapMemory::reveal(const Vector2i& p_chunk, const std::vector<overmap::Site>& p_sites, std::vector<Vector2i>& r_regions) {
    r_regions.clear();
    if (p_chunk == last_centre) return false;
    last_centre = p_chunk;

    const double reach = (SIGHT + 0.5) * (SIGHT + 0.5);
    for (int dy = -SIGHT; dy <= SIGHT; dy++) {
        for (int dx = -SIGHT; dx <= SIGHT; dx++) {
            if (dx * dx + dy * dy > reach) continue;
            const Vector2i chunk = p_chunk + Vector2i(dx, dy);
            const Vector2i region = WorldCoords::region_of_chunk(chunk.x, chunk.y);
            std::vector<uint8_t>& known = regions[WorldCoords::pack_coords(region.x, region.y)];
            if (known.empty()) known.assign(REGION * REGION, 0);
            uint8_t& cell = known[local_index(chunk, region)];
            if (cell == KNOWN) continue;
            cell = KNOWN;
            if (std::find(r_regions.begin(), r_regions.end(), region) == r_regions.end()) r_regions.push_back(region);
        }
    }

    bool new_site = false;
    for (int i = 0; i < static_cast<int>(p_sites.size()); i++) {
        const overmap::Site& site = p_sites[i];
        if (sites.count(i) || std::hypot(site.x - p_chunk.x, site.y - p_chunk.y) > site.radius + SIGHT) continue;
        sites.insert(i);
        new_site = true;
    }
    return new_site || !r_regions.empty();
}

bool MapMemory::is_known(const Vector2i& p_chunk) const {
    const Vector2i region = WorldCoords::region_of_chunk(p_chunk.x, p_chunk.y);
    const auto found = regions.find(WorldCoords::pack_coords(region.x, region.y));
    return found != regions.end() && found->second[local_index(p_chunk, region)] == KNOWN;
}

PackedByteArray MapMemory::region_mask(const Vector2i& p_region) const {
    PackedByteArray mask;
    mask.resize(REGION * REGION);
    const auto found = regions.find(WorldCoords::pack_coords(p_region.x, p_region.y));
    if (found == regions.end()) {
        mask.fill(0);
    } else {
        std::copy(found->second.begin(), found->second.end(), mask.ptrw());
    }
    return mask;
}

PackedInt32Array MapMemory::known_sites() const {
    PackedInt32Array out;
    for (int site : sites) out.push_back(site);
    return out;
}

// Each region as its corner and one bit per chunk, in base64.
Dictionary MapMemory::serialize() const {
    Array saved_regions;
    for (const auto& [key, known] : regions) {
        PackedByteArray bits;
        bits.resize(REGION * REGION / 8);
        bits.fill(0);
        uint8_t* out = bits.ptrw();
        for (int i = 0; i < REGION * REGION; i++) {
            if (known[i] == KNOWN) out[i / 8] |= static_cast<uint8_t>(1 << (i % 8));
        }
        const Vector2i region = WorldCoords::unpack_coords(key);
        Dictionary entry;
        entry["x"] = region.x;
        entry["y"] = region.y;
        entry["bits"] = Marshalls::get_singleton()->raw_to_base64(bits);
        saved_regions.push_back(entry);
    }
    Array saved_sites;
    for (int site : sites) saved_sites.push_back(site);

    Dictionary data;
    data["regions"] = saved_regions;
    data["sites"] = saved_sites;
    return data;
}

void MapMemory::deserialize(const Dictionary& p_data) {
    regions.clear();
    sites.clear();
    last_centre = Vector2i(INT32_MIN, INT32_MIN);

    const Array saved_regions = p_data["regions"];
    for (int r = 0; r < saved_regions.size(); r++) {
        const Dictionary entry = saved_regions[r];
        const PackedByteArray bits = Marshalls::get_singleton()->base64_to_raw(entry["bits"]);
        std::vector<uint8_t>& known = regions[WorldCoords::pack_coords(int(entry["x"]), int(entry["y"]))];
        known.assign(REGION * REGION, 0);
        for (int i = 0; i < REGION * REGION; i++) {
            if (bits[i / 8] & (1 << (i % 8))) known[i] = KNOWN;
        }
    }
    const Array saved_sites = p_data["sites"];
    for (int i = 0; i < saved_sites.size(); i++) sites.insert(int(saved_sites[i]));
}

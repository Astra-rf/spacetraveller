#ifndef SPACETRAVELLER_TILE_CELL_H
#define SPACETRAVELLER_TILE_CELL_H

#include <cstdint>

namespace godot {

// What fills one square: the ground, and at most one object standing on it. 0 is nothing.
struct TileCell {
    uint16_t ground = 0;
    uint16_t object = 0;

    uint16_t top() const { return object != 0 ? object : ground; }
    bool empty() const { return top() == 0; }

    // Objects go on top of the ground, and ground goes underneath the object. Walls and
    // air leave no room for one. Placing nothing takes the ground away and leaves the object.
    TileCell& place(uint16_t p_tile_id);

    // This square laid over another, which shows through wherever this one has nothing. An object
    // with no ground of its own does not appear where the ground below leaves no room for it.
    TileCell over(const TileCell& p_below) const;

    int64_t pack() const { return ground | static_cast<int64_t>(object) << 16; }
    static TileCell unpack(int64_t p_packed) {
        return {static_cast<uint16_t>(p_packed & 0xffff), static_cast<uint16_t>(p_packed >> 16 & 0xffff)};
    }
};

}

#endif // SPACETRAVELLER_TILE_CELL_H

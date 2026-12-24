#ifndef SPACETRAVELLER_LOOT_SET_DB_H
#define SPACETRAVELLER_LOOT_SET_DB_H

#include <godot_cpp/classes/object.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/string.hpp>
#include <unordered_map>
#include <cstdint>
#include <vector>
#include "database.h"
#include "loot_db.h"

namespace godot {

// What the furniture of one kind of building holds, as tile -> loot table (0 for nothing).
struct LootSetInfo {
    // One of the ways a building with the set can turn out, such as a poor or a messy home. It is a
    // loot set too, and goes before the building's own.
    struct Character {
        String set;
        int weight = 0;
    };

    std::unordered_map<uint16_t, uint16_t> tables;
    LootFill fill;
    std::vector<Character> characters;
};

class LootSetDb : public Object, public DataBase<LootSetInfo, LootSetDb> {
    GDCLASS(LootSetDb, Object)

protected:
    static void _bind_methods();
    virtual LootSetInfo _parse_row(const Dictionary &p_data) override;

public:
    LootSetDb();
    ~LootSetDb();

    void initialize_data();
    Array get_ids() const { return DataBase<LootSetInfo, LootSetDb>::get_ids(); }

    // The set itself where it has no characters.
    String pick_character(const String &p_set, Rng::Seeded &p_rng) const;
    LootFill get_fill(const String &p_set) const;
    // The loot table of a tile in a building with this set, or the tile's own where neither names it.
    uint16_t get_loot_table(const String &p_character, const String &p_set, uint16_t p_tile) const;
    String get_loot_table_name(const String &p_set, const String &p_tile) const;
};

}

#endif // SPACETRAVELLER_LOOT_SET_DB_H

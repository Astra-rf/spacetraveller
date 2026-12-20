#ifndef SPACETRAVELLER_SPRITE_LIST_H
#define SPACETRAVELLER_SPRITE_LIST_H

#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/vector2i.hpp>
#include <vector>

// Where each sprite is on the tilesheets, read from data/tilesets/sprites.json.
// Things are looked up by section ("tiles", "items", "creatures", "map", "ui") and by
// their own id, so data files do not mention sprites. All tilesheets share this layout.
namespace godot::SpriteList {

bool has(const String& p_section, const String& p_name);

// The position of a sprite, in columns and rows. Unknown names give the "?" sprite.
Vector2i find(const String& p_section, const String& p_name);

// All the variants of a sprite. A variant that is listed twice is picked twice as often.
std::vector<Vector2i> find_all(const String& p_section, const String& p_name);

// Autotiled sprites are rows of 16 pieces. Their positions are those of the first piece.
bool is_autotile(const String& p_section, const String& p_name);

// Tall sprites continue in the cell above their position.
bool is_tall(const String& p_section, const String& p_name);

// "<race>_<job>" if there is such a sprite, otherwise the plain sprite of the race.
Vector2i find_creature(const String& p_race, const String& p_job);

}

#endif // SPACETRAVELLER_SPRITE_LIST_H

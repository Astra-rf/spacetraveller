#ifndef SPACETRAVELLER_SPRITE_LIST_H
#define SPACETRAVELLER_SPRITE_LIST_H

#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/vector2i.hpp>
#include <vector>

// Where each sprite of the current tileset is on its joined tilesheet.
// Things are looked up by section ("tiles", "items", "entities", "ui") and by
// their own id, so data files do not mention sprites. The "objects" and
// "autotiles" sheets hold tiles too, and are looked up under "tiles". The "entities" sheet
// is joined separately, with those of the humanoid folder. Those of hair and eyes are
// looked up with their color, such as "hair_brown".
namespace godot::SpriteList {

// Takes the sprites of each sheet, and the row each sheet starts at on the joined one.
void load(const Dictionary& p_sheets, const Dictionary& p_first_rows);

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

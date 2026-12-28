#include "sprite_list.h"
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/utility_functions.hpp>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace godot::SpriteList {

namespace {

using Positions = std::vector<Vector2i>;

struct Sprite {
    Positions positions;
    bool autotile = false;
    bool tall = false;
};

std::string make_key(const String& p_section, const String& p_name) {
    return std::string((p_section + String("/") + p_name).utf8().get_data());
}

std::unordered_map<std::string, Sprite> list;
std::unordered_set<std::string> reported;

const Sprite* lookup(const String& p_section, const String& p_name) {
    const auto it = list.find(make_key(p_section, p_name));
    return it != list.end() ? &it->second : nullptr;
}

Positions read_positions(const Array& p_value, int p_first_row) {
    if (p_value.size() == 2 && p_value[0].get_type() != Variant::ARRAY) {
        return {Vector2i(p_value[0], static_cast<int>(p_value[1]) + p_first_row)};
    }
    Positions positions;
    for (int i = 0; i < p_value.size(); ++i) {
        const Array position = p_value[i];
        if (position.size() == 2) positions.push_back(Vector2i(position[0], static_cast<int>(position[1]) + p_first_row));
    }
    return positions;
}

}

void load(const Dictionary& p_sheets, const Dictionary& p_first_rows) {
    list.clear();
    reported.clear();
    const Array sheet_names = p_sheets.keys();
    for (int i = 0; i < sheet_names.size(); ++i) {
        const String sheet = sheet_names[i];
        const String section = sheet == "objects" || sheet == "autotiles" ? String("tiles") : sheet;
        const int first_row = p_first_rows.get(sheet, 0);
        const Dictionary sprites = p_sheets[sheet];
        const Array names = sprites.keys();
        for (int j = 0; j < names.size(); ++j) {
            const Variant entry = sprites[names[j]];
            const Dictionary options = entry.get_type() == Variant::DICTIONARY ? Dictionary(entry) : Dictionary();
            Sprite sprite;
            sprite.positions = read_positions(options.is_empty() ? Array(entry) : Array(options.get("at", Array())), first_row);
            sprite.autotile = sheet == "autotiles";
            sprite.tall = options.get("tall", false);
            if (!sprite.positions.empty()) list[make_key(section, names[j])] = sprite;
        }
    }
}

bool has(const String& p_section, const String& p_name) {
    return lookup(p_section, p_name) != nullptr;
}

std::vector<Vector2i> find_all(const String& p_section, const String& p_name) {
    if (const Sprite* sprite = lookup(p_section, p_name)) return sprite->positions;

    if (reported.insert(make_key(p_section, p_name)).second) {
        UtilityFunctions::push_warning("No sprite for '", p_name, "' under '", p_section, "' in the current tileset");
    }
    const Sprite* missing = lookup(p_section == "entities" ? p_section : String("ui"), "missing");
    return missing ? missing->positions : Positions{Vector2i(0, 0)};
}

bool is_autotile(const String& p_section, const String& p_name) {
    const Sprite* sprite = lookup(p_section, p_name);
    return sprite && sprite->autotile;
}

bool is_tall(const String& p_section, const String& p_name) {
    const Sprite* sprite = lookup(p_section, p_name);
    return sprite && sprite->tall;
}

Vector2i find(const String& p_section, const String& p_name) {
    return find_all(p_section, p_name)[0];
}

Vector2i find_creature(const String& p_race, const String& p_job) {
    const String with_job = p_race + String("_") + p_job;
    return find("entities", !p_job.is_empty() && has("entities", with_job) ? with_job : p_race);
}

}

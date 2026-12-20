#include "sprite_list.h"
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/utility_functions.hpp>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace godot::SpriteList {

namespace {

constexpr const char* LIST_PATH = "res://data/tilesets/sprites.json";

using Positions = std::vector<Vector2i>;

std::string make_key(const String& p_section, const String& p_name) {
    return std::string((p_section + String("/") + p_name).utf8().get_data());
}

std::unordered_map<std::string, Positions> load_list() {
    std::unordered_map<std::string, Positions> list;
    const Variant parsed = JSON::parse_string(FileAccess::get_file_as_string(LIST_PATH));
    if (parsed.get_type() != Variant::DICTIONARY) {
        UtilityFunctions::push_error("Could not read the list of sprites: ", LIST_PATH);
        return list;
    }

    const Dictionary sections = parsed;
    const Array section_names = sections.keys();
    for (int i = 0; i < section_names.size(); ++i) {
        const Dictionary sprites = sections[section_names[i]];
        const Array names = sprites.keys();
        for (int j = 0; j < names.size(); ++j) {
            const Array value = sprites[names[j]];
            Positions positions;
            if (value.size() == 2 && value[0].get_type() != Variant::ARRAY) {
                positions.push_back(Vector2i(value[0], value[1]));
            } else {
                for (int k = 0; k < value.size(); ++k) {
                    const Array position = value[k];
                    if (position.size() == 2) {
                        positions.push_back(Vector2i(position[0], position[1]));
                    }
                }
            }
            if (!positions.empty()) {
                list[make_key(section_names[i], names[j])] = positions;
            }
        }
    }
    return list;
}

const Positions* lookup(const String& p_section, const String& p_name) {
    static const std::unordered_map<std::string, Positions> list = load_list();
    const auto it = list.find(make_key(p_section, p_name));
    return it != list.end() ? &it->second : nullptr;
}

}

bool has(const String& p_section, const String& p_name) {
    return lookup(p_section, p_name) != nullptr;
}

std::vector<Vector2i> find_all(const String& p_section, const String& p_name) {
    if (const Positions* positions = lookup(p_section, p_name)) return *positions;

    static std::unordered_set<std::string> reported;
    if (reported.insert(make_key(p_section, p_name)).second) {
        UtilityFunctions::push_warning("No sprite for '", p_name, "' under '", p_section, "' in ", LIST_PATH);
    }
    const Positions* missing = lookup("ui", "missing");
    return missing ? *missing : Positions{Vector2i(0, 0)};
}

Vector2i find(const String& p_section, const String& p_name) {
    return find_all(p_section, p_name)[0];
}

Vector2i find_creature(const String& p_race, const String& p_job) {
    const String with_job = p_race + String("_") + p_job;
    return find("creatures", !p_job.is_empty() && has("creatures", with_job) ? with_job : p_race);
}

}

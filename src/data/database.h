#ifndef SPACETRAVELLER_DATABASE_H
#define SPACETRAVELLER_DATABASE_H

#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/variant/variant.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/vector2i.hpp>
#include <godot_cpp/variant/utility_functions.hpp>
#include "core/string_hasher.h"
#include "core/tag_registry.h"
#include <unordered_map>
#include <algorithm>

namespace godot {

template <typename T, typename Derived>
class DataBase {
protected:
    static Derived *singleton;
    std::unordered_map<String, T, StringHasher> cache;

    virtual T _parse_row(const Dictionary &p_data) = 0;
    virtual bool _validate_row(const Dictionary &p_data, String &r_error) const {
        return true;
    }

    bool validate_row(const Dictionary &p_data) const {
        String error;
        if (_validate_row(p_data, error)) return true;

        UtilityFunctions::push_error(
            Derived::get_class_static(),
            " rejected '",
            String(p_data.get("id", "<missing id>")),
            "': ",
            error
        );
        return false;
    }

    // A row with a "base" is a copy of that row of the same file, apart from what it sets itself.
    static Dictionary with_base(const Dictionary &p_row, const Dictionary &p_file) {
        Dictionary row = Dictionary(p_file.get(p_row["base"], Dictionary())).duplicate();
        row.merge(p_row, true);
        return row;
    }

    void load_json_file(const String &p_path) {
        String json_text = FileAccess::get_file_as_string(p_path);
        if (json_text.is_empty()) return;

        Ref<JSON> json;
        json.instantiate();
        if (json->parse(json_text) != OK) return;

        Variant data = json->get_data();
        if (data.get_type() == Variant::ARRAY) {
            Array arr = data;
            for (int i = 0; i < arr.size(); i++) {
                Dictionary item = arr[i];
                if (item.has("id") && validate_row(item)) {
                    cache[item["id"]] = _parse_row(item);
                }
            }
        } else if (data.get_type() == Variant::DICTIONARY) {
            Dictionary dict = data;
            if (dict.has("id")) {
                if (validate_row(dict)) {
                    cache[dict["id"]] = _parse_row(dict);
                }
            } else {
                Array keys = dict.keys();
                for (int i = 0; i < keys.size(); i++) {
                    Variant val = dict[keys[i]];
                    if (val.get_type() == Variant::DICTIONARY) {
                        Dictionary item = val;
                        if (!item.has("id")) item["id"] = keys[i];
                        if (item.has("base")) item = with_base(item, dict);
                        if (validate_row(item)) {
                            cache[keys[i]] = _parse_row(item);
                        }
                    }
                }
            }
        }
    }

public:
    static Derived *get_singleton() { return singleton; };
    
    static void create_singleton() {
        if (!singleton) singleton = memnew(Derived);
    }
    
    static void delete_singleton() {
        if (singleton) {
            memdelete(singleton);
            singleton = nullptr;
        }
    }

    void load_directory(const String &p_path) {
        Ref<DirAccess> dir = DirAccess::open(p_path);
        if (dir.is_null()) return;

        dir->list_dir_begin();
        String file_name = dir->get_next();
        while (file_name != "") {
            if (dir->current_is_dir()) {
                if (file_name != "." && file_name != "..") {
                    load_directory(p_path.path_join(file_name));
                }
            } else if (file_name.ends_with(".json")) {
                load_json_file(p_path.path_join(file_name));
            }
            file_name = dir->get_next();
        }
    }

    void initialize_data(const String &p_path) {
        cache.clear();
        load_directory(p_path);
        UtilityFunctions::print(Derived::get_class_static(), " initialized with ", cache.size(), " items from ", p_path);
    }

    const T* get_info(const String &p_id) const {
        auto it = cache.find(p_id);
        return (it != cache.end()) ? &it->second : nullptr;
    }

    Array get_ids() const {
        std::vector<String> sorted_ids;
        sorted_ids.reserve(cache.size());
        for (const auto& pair : cache) {
            sorted_ids.push_back(pair.first);
        }
        std::sort(sorted_ids.begin(), sorted_ids.end());

        Array ids;
        for (const String& id : sorted_ids) {
            ids.push_back(id);
        }
        return ids;
    }
    
    std::vector<uint16_t> _parse_tags(const Variant &p_tags) {
        std::vector<uint16_t> tag_ids;
        if (p_tags.get_type() != Variant::ARRAY) return tag_ids;

        Array arr = p_tags;
        TagRegistry *reg = TagRegistry::get_singleton();
        if (!reg) return tag_ids;

        for (int i = 0; i < arr.size(); i++) {
            String tag_name = arr[i];
            uint16_t id = reg->register_tag(tag_name);
            tag_ids.push_back(id);
        }

        std::sort(tag_ids.begin(), tag_ids.end());
        return tag_ids;
    }

    static Vector2i variant_to_vector2i(const Variant &p_var, const Vector2i &p_default = Vector2i(-1, -1)) {
        if (p_var.get_type() == Variant::ARRAY) {
            Array arr = p_var;
            if (arr.size() >= 2) return Vector2i(arr[0], arr[1]);
        } else if (p_var.get_type() == Variant::VECTOR2I) {
            return p_var;
        }
        return p_default;
    }
};

}

#endif // ! SPACETRAVELLER_DATABASE_H

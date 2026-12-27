#include "person_class_db.h"
#include <godot_cpp/core/class_db.hpp>

namespace godot {

template<> PersonClassDb* DataBase<PersonClassInfo, PersonClassDb>::singleton = nullptr;

void PersonClassDb::_bind_methods() {
    ClassDB::bind_static_method("PersonClassDb", D_METHOD("get_singleton"), &PersonClassDb::get_singleton);
    ClassDB::bind_method(D_METHOD("initialize_data"), &PersonClassDb::initialize_data);
    ClassDB::bind_method(D_METHOD("get_ids"), &PersonClassDb::get_ids);
}

PersonClassInfo PersonClassDb::_parse_row(const Dictionary &p_data) {
    PersonClassInfo info;
    info.display_name = p_data.get("display_name", "");
    info.hair_colors = p_data.get("hair_colors", Array());
    info.eye_colors = p_data.get("eye_colors", Array());
    info.outfits = p_data.get("outfits", Dictionary());
    return info;
}

}

#ifndef SPACETRAVELLER_PERSON_CLASS_DB_H
#define SPACETRAVELLER_PERSON_CLASS_DB_H

#include <godot_cpp/classes/object.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/string.hpp>
#include "database.h"

namespace godot {

// Who a person is, such as a villager, noble or mage. What they do all day is their job.
struct PersonClassInfo {
    String display_name;
    Array hair_colors; // Also of beards
    Array eye_colors;
    Dictionary outfits; // Gender to choices of an item, or of an outfit and a hat. Empty if drawn as a single sprite
};

class PersonClassDb : public Object, public DataBase<PersonClassInfo, PersonClassDb> {
    GDCLASS(PersonClassDb, Object)

protected:
    static void _bind_methods();
    virtual PersonClassInfo _parse_row(const Dictionary &p_data) override;

public:
    void initialize_data() { DataBase::initialize_data("res://data/classes"); }
    Array get_ids() const { return DataBase::get_ids(); }
};

}

#endif // SPACETRAVELLER_PERSON_CLASS_DB_H

#ifndef SPACETRAVELLER_JOB_DB_H
#define SPACETRAVELLER_JOB_DB_H

#include <godot_cpp/classes/object.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/vector2i.hpp>
#include <vector>
#include "database.h"

namespace godot {

struct ScheduleWindow {
    static constexpr int AWAY_RADIUS = 72;

    int start_second = 0;
    int end_second = 0;
    std::vector<String> tags;
    bool away = false;
    float chance = 1.0f;
    int jitter_seconds = 0;
    int radius = AWAY_RADIUS;

    bool contains(int p_second_of_day) const {
        if (start_second == end_second) return true;
        return start_second < end_second
            ? p_second_of_day >= start_second && p_second_of_day < end_second
            : p_second_of_day >= start_second || p_second_of_day < end_second;
    }
};

struct JobInfo {
    String id;
    String display_name;
    std::vector<String> dialogues;
    String reaction_policy;
    String downed_target_policy;
    int reaction_radius = 0;
    String default_ai_state;
    String faction;
    std::vector<String> traits;
    std::vector<String> context_tags;
    std::vector<String> quest_kinds;
    uint16_t vendor_loot_table = 0;
    Dictionary quest_loot_tables;
    std::vector<ScheduleWindow> schedule;
    String person_class; // Empty for the usual one of the race
    Variant outfits; // As in PersonClassInfo, worn instead of those of the class. Null if the job has none
    Array weapons; // Choices of the weapon in hand. Empty for bare hands

    int schedule_window_at(int64_t p_calendar_turn, const Vector2i& p_home) const;
};

class JobDb : public Object, public DataBase<JobInfo, JobDb> {
    GDCLASS(JobDb, Object)

protected:
    static void _bind_methods();
    virtual JobInfo _parse_row(const Dictionary &p_data) override;

public:
    JobDb();
    ~JobDb();

    void initialize_data() { DataBase<JobInfo, JobDb>::initialize_data("res://data/jobs"); }
    Array get_ids() const { return DataBase<JobInfo, JobDb>::get_ids(); }

    const JobInfo* get_job_info(const String &p_id) const;

    String get_display_name(const String &p_id) const;
    Array get_dialogues(const String &p_id) const;
    String get_reaction_policy(const String &p_id) const;
    int get_reaction_radius(const String &p_id) const;
    String get_default_ai_state(const String &p_id) const;
    String get_faction(const String &p_id) const;
    Array get_traits(const String &p_id) const;
    Array get_context_tags(const String &p_id) const;
    Array get_quest_kinds(const String &p_id) const;
    String get_vendor_loot_table(const String &p_id) const;
    Dictionary get_quest_loot_tables(const String &p_id) const;
};

}

#endif // SPACETRAVELLER_JOB_DB_H

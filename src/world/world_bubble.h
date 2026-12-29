#ifndef SPACETRAVELLER_WORLD_BUBBLE_H
#define SPACETRAVELLER_WORLD_BUBBLE_H

#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/rect2i.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/vector2i.hpp>
#include <godot_cpp/variant/vector3i.hpp>
#include <godot_cpp/variant/color.hpp>
#include <cstdint>
#include <functional>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "cell_data.h"
#include "data/tile_cell.h"
#include "cell_area.h"
#include "light_map.h"
#include "traversal_snapshot.h"
#include "entities/entity.h"

namespace godot {

class EntityPool;
class EntityLedger;
class ItemDb;
class RaceDb;
class TileDb;

class WorldBubble {
public:
    using TileSource = std::function<TileCell(int world_x, int world_y, int world_z)>;
    using EntityMarkSource = std::function<Color(uint32_t entity_id)>;

    enum Layer {
        LAYER_TILE = 0,
        LAYER_INDICATOR = 1,
        LAYER_MAX
    };

    struct CellEntity {
        uint32_t entity_id;
    };

    struct CellVisual {
        bool draw_item = false;
        uint16_t item_id = 0;
        TileCell tile;
        bool draw_below_tile = false;
        TileCell below_tile;
        int below_depth = 0;
        LightLevel light_level = LightLevel::Bright;
        bool occluded = false;
        bool seen = true;
        uint16_t entity_sprite_id = 0;
        uint16_t entity_atlas_x = 0;
        uint16_t entity_atlas_y = 0;
        const std::vector<Vector2i>* entity_layers = nullptr; // Drawn instead of the single sprite
        bool entity_downed = false;
        bool entity_faces_right = false;
        Color entity_mark = Color(0, 0, 0, 0);
        bool draw_overlay = false;
        uint16_t overlay_atlas_x = 0;
        uint16_t overlay_atlas_y = 0;
        Color overlay_color = Color(1, 1, 1, 1);
    };

    using CellVisuals = std::unordered_map<uint64_t, CellVisual>;

    struct BubbleSnapshot {
        CellVisuals cells[LAYER_MAX];
    };

    struct Overlay {
        uint16_t atlas_x = 0;
        uint16_t atlas_y = 0;
        Color color = Color(1, 1, 1, 1);
        float lifetime = -1.0f; // seconds; < 0 = persistent until removed
        float age = 0.0f;
        bool always_visible = false;
    };

private:
    CellData cell_data;
    std::unordered_map<uint64_t, TileCell> tile_overrides[LAYER_MAX];
    std::unordered_map<uint64_t, TileCell> generated_tile_cache[LAYER_MAX];
    std::unordered_set<uint64_t> seen_cells;
    std::unordered_set<uint64_t> visible_cells;
    std::vector<uint64_t> newly_seen_cells;
    std::unordered_map<uint64_t, LightSample> current_light_samples;
    std::unordered_set<uint64_t> active_cells;
    std::vector<uint64_t> newly_active_cells;
    std::unordered_map<uint64_t, CellEntity> entity_positions;
    std::unordered_map<uint64_t, Overlay> overlays;
    std::unordered_map<uint64_t, Dictionary> tile_metadata;

    EntityPool* entity_pool_source = nullptr;
    const EntityLedger* entity_ledger_source = nullptr;

    int active_radius = 32;
    int vision_radius = 32;
    int player_minimum_light_radius = 2;
    LightStrength sky_light_strength = LIGHT_STRENGTH_DAYLIGHT;
    int sky_sight_range = 60;
    Vector3i natural_light_origin;
    LightStrength natural_light_at_origin = LIGHT_STRENGTH_DAYLIGHT;
    int active_z = 0;
    uint64_t traversal_revision = 1;
    TileSource tile_source = nullptr;
    EntityMarkSource entity_mark_source = nullptr;

    uint64_t make_cell_key(int world_x, int world_y) const;
    uint64_t make_cell_key_at_z(int world_x, int world_y, int world_z) const;
    const TileCell* find_cell(int layer, uint64_t cell_key) const;
    TileCell resolve_cell(int layer, uint64_t cell_key, int world_x, int world_y, int world_z);
    uint16_t resolve_tile_id(int layer, uint64_t cell_key, int world_x, int world_y, int world_z) {
        return resolve_cell(layer, cell_key, world_x, world_y, world_z).top();
    }
    std::vector<LightEmitter> collect_light_emitters(
        const Vector2i& p_origin,
        const std::vector<uint64_t>& p_offset_keys,
        const EntityLedger* p_ledger
    );
    void collect_tile_light_emitters(
        const Vector2i& p_origin,
        const std::vector<uint64_t>& p_offset_keys,
        TileDb* p_tile_db,
        std::vector<LightEmitter>& r_emitters
    );
    void collect_dropped_item_light_emitters(
        const Vector2i& p_origin,
        const std::vector<uint64_t>& p_offset_keys,
        ItemDb* p_item_db,
        std::vector<LightEmitter>& r_emitters
    );
    void collect_entity_light_emitters(
        const Vector2i& p_origin,
        const std::unordered_set<uint64_t>& p_offset_lookup,
        const EntityLedger* p_ledger,
        ItemDb* p_item_db,
        RaceDb* p_race_db,
        std::vector<LightEmitter>& r_emitters
    );
    LightStrength get_apparent_light_strength(const Vector2i& p_view_origin, int p_world_x, int p_world_y, int p_world_z);
    LightLevel get_apparent_light_level(const Vector2i& p_view_origin, int p_world_x, int p_world_y, int p_world_z);

public:
    WorldBubble() = default;

    void set_tile_source(TileSource p_source) { tile_source = p_source; }
    void set_entity_mark_source(EntityMarkSource p_source) { entity_mark_source = p_source; }
    void set_active_radius(int p_radius) { active_radius = p_radius; }
    int get_active_radius() const { return active_radius; }
    void set_player_vision_radius(int p_radius) { vision_radius = p_radius; }
    int get_player_vision_radius() const { return vision_radius; }
    void set_player_minimum_light_radius(int p_radius) { player_minimum_light_radius = p_radius < 0 ? 0 : p_radius; }
    int get_player_minimum_light_radius() const { return player_minimum_light_radius; }
    void set_sky_light_strength(LightStrength p_strength) { sky_light_strength = p_strength; }
    LightStrength get_sky_light_strength() const { return sky_light_strength; }
    void set_sky_sight_range(int p_range) { sky_sight_range = p_range; }
    int get_sky_sight_range() const { return sky_sight_range; }
    bool sky_limits_sight(int z, LightStrength p_light) const { return z >= 0 && p_light <= sky_light_strength; }
    void set_world_bubble_radius(int p_radius) {
        set_active_radius(p_radius);
        set_player_vision_radius(p_radius);
    }
    int get_world_bubble_radius() const { return get_active_radius(); }
    void set_active_z(int p_z) { active_z = p_z; }
    int get_active_z() const { return active_z; }
    uint64_t get_traversal_revision() const { return traversal_revision; }
    CellArea get_active_area(const Vector2i& center) const { return CellArea::square(center, active_z, active_radius); }
    CellArea get_player_vision_area(const Vector2i& center) const { return CellArea::circle(center, active_z, vision_radius); }

    void place_tile(int x, int y, const String& tile_id, Layer p_layer = LAYER_TILE);
    void place_tile_id(int x, int y, uint16_t tile_id, Layer p_layer = LAYER_TILE);
    void set_cell(int x, int y, const TileCell& cell, Layer p_layer = LAYER_TILE);
    TileCell get_cell(int x, int y, Layer p_layer = LAYER_TILE) const;
    String get_tile_at(int x, int y, Layer p_layer = LAYER_TILE) const;
    void fill_tiles(int x, int y, const String& tile_id, const Vector2i& playerPos, const Rect2i& mask = Rect2i(), bool invert_mask = false, bool p_contiguous = true, Layer p_layer = LAYER_TILE);

    const DroppedItem* get_top_item(int x, int y) const;

    void drop_item(const Vector2i& pos, uint16_t item_id, int amount);
    int remove_item(const Vector2i& pos, uint16_t item_id, int amount);
    int peek_item_amount(const Vector2i& pos, uint16_t item_id) const;
    Array get_items_at(const Vector2i& pos) const;
    bool has_items(const Vector2i& pos) const;

    void set_tile_metadata(const Vector2i& pos, const Dictionary& data);
    Dictionary get_tile_metadata(const Vector2i& pos) const;
    void clear_tile_metadata(const Vector2i& pos);
    void clear_all_tile_metadata();
    Dictionary serialize_tile_metadata() const;
    void deserialize_tile_metadata(const Dictionary& data);

    Dictionary serialize_ground_items() const;
    void deserialize_ground_items(const Dictionary& data);

    void invalidate_tile_cache(int world_x, int world_y, Layer p_layer = LAYER_TILE);
    void invalidate_region_cache(const Rect2i& p_rect, Layer p_layer = LAYER_TILE);
    void clear_cache(Layer p_layer = LAYER_TILE);
    void clear_all_caches();

    Dictionary get_tile_id_cache(Layer p_layer = LAYER_TILE) const;
    void set_tile_id_cache(const Dictionary& p_cache, Layer p_layer = LAYER_TILE);
    void merge_tile_id_cache(const Dictionary& p_cache, Layer p_layer = LAYER_TILE);
    const std::unordered_map<uint64_t, TileCell>& get_tile_overrides(Layer p_layer = LAYER_TILE) const {
        return tile_overrides[p_layer];
    }

    Array get_seen_cells() const;
    Array get_seen_cells_at_z(int z) const;
    void set_seen_cells(const Array& p_seen);
    bool is_cell_seen(int x, int y) const;
    bool is_cell_visible(int x, int y) const;
    std::vector<uint64_t> consume_newly_seen_cells();
    void update_active_area(const CellArea& area);
    std::vector<uint64_t> consume_newly_active_cells();
    void clear_active_area();

    void set_entity_pool(EntityPool* pool) { entity_pool_source = pool; }
    void set_entity_ledger(const EntityLedger* ledger) {
        entity_ledger_source = ledger;
    }
    bool set_entity(int x, int y, uint32_t entity_id);
    void force_set_entity(int x, int y, uint32_t entity_id);
    void remove_entity(int x, int y);
    bool update_entity_position(int old_x, int old_y, int new_x, int new_y, uint32_t entity_id);
    void clear_entities();
    void rebuild_from_pool();
    const CellEntity* get_entity_at(int x, int y) const;

    void add_overlay(int x, int y, uint16_t atlas_x, uint16_t atlas_y, const Color& color, float lifetime = -1.0f, bool always_visible = false);
    void remove_overlay(int x, int y);
    void clear_overlays();
    bool tick_overlays(float delta);
    bool has_timed_overlays() const;

    // The tile on top: the object if there is one, else the ground.
    uint16_t query_tile_id(int x, int y);
    uint16_t query_tile_id_at_z(int x, int y, int z);
    TileCell query_cell(int x, int y) { return query_cell_at_z(x, y, active_z); }
    TileCell query_cell_at_z(int x, int y, int z);
    TraversalSnapshot build_traversal_snapshot(
        const Vector2i& start,
        const EntityLedger* ledger = nullptr,
        uint32_t entity_id = UINT32_MAX,
        const String& traversal_profile = "",
        bool allow_openable_tiles = false
    );

    const std::unordered_map<uint64_t, TileCell>& get_tile_cache(Layer p_layer = LAYER_TILE) const {
        return generated_tile_cache[p_layer];
    }

    void update_lighting(
        const Vector2i& p_origin,
        const std::vector<uint64_t>& p_offset_keys,
        bool p_lighting_enabled,
        const EntityLedger* p_ledger = nullptr
    );
    LightLevel get_current_light_level(uint64_t p_cell_key) const;
    LightLevel get_light_level_at(int x, int y) const;
    LightStrength get_natural_light_strength(int x, int y, int z) const;
    LightLevel get_natural_light_level(int x, int y, int z) const;
    bool reveals_dynamics_at(const Vector2i& p_viewer, int x, int y, LightLevel p_level) const;
    // Whether a creature on this tile is drawn, going by the last update of the view.
    bool shows_entity_at(const Vector2i& p_viewer, int x, int y);

    void update_visibility(
        const Vector2i& player_pos,
        const std::vector<uint64_t>& offset_keys,
        bool occlusion_enabled
    );

    BubbleSnapshot build_snapshot(
        const Vector2i& render_focus,
        const Vector2i& view_origin,
        const std::vector<uint64_t>& offset_keys,
        bool occlusion_enabled
    );
};

}

#endif // SPACETRAVELLER_WORLD_BUBBLE_H

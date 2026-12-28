#ifndef SPACETRAVELLER_FAST_TILEMAP_H
#define SPACETRAVELLER_FAST_TILEMAP_H

#include <godot_cpp/classes/node2d.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/variant/rect2i.hpp>
#include <godot_cpp/variant/vector2i.hpp>
#include <godot_cpp/variant/rid.hpp>
#include <godot_cpp/variant/color.hpp>
#include <unordered_map>
#include <vector>
#include "data/tile_db.h"
#include "world_bubble.h"
#include "core/rng.h"

namespace godot {

class FastTileMap : public Node2D {
    GDCLASS(FastTileMap, Node2D)

public:
    enum Layer {
        LAYER_TILE = 0,
        LAYER_INDICATOR = 1,
        LAYER_MAX = 2
    };

    struct LayerProperties {
        int z_index;
        Color seen_modulation;
        Color hidden_modulation;
        bool has_items;
    };

    static const LayerProperties LAYER_PROPS[LAYER_MAX];

protected:
    static void _bind_methods();

    static const int TILE_SIZE = 12;

    int world_bubble_size = 64;
    int world_bubble_radius = 32;
    int spacing = 0;
    int world_seed = 0;

    std::unordered_map<uint64_t, RID> tile_rids[LAYER_MAX];
    std::unordered_map<uint64_t, RID> entity_rids;

    Ref<Texture2D> tilesheet;
    Ref<Texture2D> entity_sheet;
    std::vector<Vector2i> wall_shadows; // North, west, both

    WorldBubble* bubble_source = nullptr;

    inline static bool autotile_enabled = false;
    bool occlusion_enabled = false;
    bool show_items = true;
    bool show_entities = true;

    Vector2i last_render_focus;
    Vector2i last_view_origin;
    bool has_rendered = false;

    void free_canvas_items();
    void draw_entity_at(int ox, int oy, const WorldBubble::CellVisual& visual, RenderingServer* rs);
    void draw_item_at(int ox, int oy, uint16_t item_id, RenderingServer* rs, RID texture_rid, class ItemDb* item_db, Layer p_layer = LAYER_TILE);
    void update_tile_at(int ox, int oy, const Vector2i& render_focus, const TileCell& tile, const WorldBubble::CellVisuals& cells, RenderingServer* rs, RID texture_rid, TileDb* tile_db, Layer p_layer = LAYER_TILE);
    void draw_below_tile_at(int ox, int oy, const Vector2i& render_focus, const TileCell& tile, int depth, const WorldBubble::CellVisuals& cells, RenderingServer* rs, RID texture_rid, TileDb* tile_db);

    void draw_cells(const std::vector<uint64_t>& p_offset_keys, const WorldBubble::BubbleSnapshot& snapshot);
    void _draw_tile(RID tile_rid, const TileCell& tile, int ox, int oy, const Vector2i& render_focus, int depth, const WorldBubble::CellVisuals& cells, RenderingServer* rs, RID texture_rid, TileDb* tile_db) const;
    Vector2i _pick_sprite(const TileInfo* info, int ox, int oy, const Vector2i& render_focus, int depth, const WorldBubble::CellVisuals& cells, TileDb* tile_db) const;

    uint32_t _get_variant_index(int x, int y, int variant_count) const {
        return Rng::variant_index(static_cast<uint32_t>(world_seed), x, y, static_cast<uint32_t>(variant_count));
    }

public:
    FastTileMap();
    ~FastTileMap();

    void set_tilesheet(const Ref<Texture2D>& texture);
    Ref<Texture2D> get_tilesheet() const;
    void set_entity_sheet(const Ref<Texture2D>& texture) { entity_sheet = texture; } // Set it before set_tilesheet
    Ref<Texture2D> get_entity_sheet() const { return entity_sheet; }

    void set_bubble(WorldBubble* p_bubble) { bubble_source = p_bubble; }
    WorldBubble* get_bubble() const { return bubble_source; }
    void set_occlusion_enabled(bool p_enabled) { occlusion_enabled = p_enabled; }
    bool is_occlusion_enabled() const { return occlusion_enabled; }
    void set_show_items(bool p_enabled) { show_items = p_enabled; }
    bool get_show_items() const { return show_items; }
    void set_show_entities(bool p_enabled) { show_entities = p_enabled; }
    bool get_show_entities() const { return show_entities; }

    void set_spacing(int p_spacing) { spacing = p_spacing; }
    int get_spacing() const { return spacing; }
    int get_cell_size() const { return TILE_SIZE + spacing; }

    void set_world_seed(int p_seed) { world_seed = p_seed; }
    int get_world_seed() const { return world_seed; }

    static int get_tile_size() { return TILE_SIZE; }
    // The sprites and their size apply to every renderer. Set them before set_tilesheet.
    static void load_sprites(const Dictionary& p_sheets, const Dictionary& p_first_rows);
    static void set_sprite_size(int p_size);
    static void set_entity_size(int p_size);
    static int get_sprite_size();
    static void set_autotile_enabled(bool p_enabled) { autotile_enabled = p_enabled; }
    static Rect2 get_sprite_region(const Vector2i& p_atlas);
    static Rect2 get_entity_region(const Vector2i& p_atlas);
    // Where to draw a frame of the entity sheet, with its feet in the middle of the bottom edge of the square at p_corner.
    static Rect2 get_entity_rect(const Vector2& p_corner);
    static Vector2i find_sprite(const String& p_section, const String& p_name);
    void set_world_bubble_size(int p_size);
    int get_world_bubble_size() const { return world_bubble_size; }
    int get_world_bubble_radius() const { return world_bubble_radius; }

    void init_world_bubble(const Vector2i& playerPos, bool is_square = true);
    std::vector<uint64_t> get_render_offset_keys() const;
    void update_visuals(const Vector2i& render_focus, const Vector2i& view_origin);
    // Redraws only these world cells, where nothing else has changed.
    void update_area(const Rect2i& p_area);
    void _process(double delta) override;
};

}

#endif // SPACETRAVELLER_FAST_TILEMAP_H

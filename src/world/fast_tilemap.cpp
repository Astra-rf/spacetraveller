#include "fast_tilemap.h"
#include "cell_area.h"
#include "data/item_db.h"
#include "data/race_db.h"
#include "data/tile_db.h"
#include "core/sprite_list.h"
#include "core/tilesheet_layout.h"
#include "core/world_coords.h"
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <algorithm>
#include <vector>

using namespace godot;

const FastTileMap::LayerProperties FastTileMap::LAYER_PROPS[LAYER_MAX] = {
    { 0, Color(0.4f, 0.4f, 0.5f, 1.0f), Color(0.0f, 0.0f, 0.0f, 1.0f), true },
    { 1, Color(1.0f, 1.0f, 1.0f, 1.0f), Color(0.0f, 0.0f, 0.0f, 0.0f), false }
};

namespace {

Color modulation_for_light_level(LightLevel p_level) {
    switch (p_level) {
        case LightLevel::Bright:
            return Color(1.0f, 1.0f, 1.0f, 1.0f);
        case LightLevel::Lit:
            return Color(0.72f, 0.74f, 0.78f, 1.0f);
        case LightLevel::Low:
            return Color(0.54f, 0.56f, 0.68f, 1.0f);
        case LightLevel::Blank:
        default:
            return Color(0.0f, 0.0f, 0.0f, 1.0f);
    }
}

enum Side { SIDE_NORTH = 1, SIDE_EAST = 2, SIDE_SOUTH = 4, SIDE_WEST = 8 };

TileCell tile_at(const WorldBubble::CellVisuals& p_cells, int ox, int oy, int p_depth) {
    const auto it = p_cells.find(WorldCoords::pack_coords(ox, oy));
    if (it == p_cells.end()) return {};
    const WorldBubble::CellVisual& cell = it->second;
    if (p_depth == 0) return cell.tile;
    return cell.draw_below_tile && cell.below_depth == p_depth ? cell.below_tile : TileCell{};
}

// Whether a square's ground or its object passes a test.
template<typename Test>
bool either(const TileCell& p_tile, const TileDb* p_tile_db, Test p_test) {
    const TileInfo* ground = p_tile.ground != 0 ? p_tile_db->get_tile_info(p_tile.ground) : nullptr;
    const TileInfo* object = p_tile.object != 0 ? p_tile_db->get_tile_info(p_tile.object) : nullptr;
    return (ground && p_test(*ground)) || (object && p_test(*object));
}

}

void FastTileMap::_bind_methods() {
    ClassDB::bind_method(D_METHOD("set_tilesheet", "texture"), &FastTileMap::set_tilesheet);
    ClassDB::bind_method(D_METHOD("get_tilesheet"), &FastTileMap::get_tilesheet);
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "tilesheet", PROPERTY_HINT_RESOURCE_TYPE, "Texture2D"), "set_tilesheet", "get_tilesheet");
    ClassDB::bind_method(D_METHOD("set_entity_sheet", "texture"), &FastTileMap::set_entity_sheet);
    ClassDB::bind_method(D_METHOD("get_entity_sheet"), &FastTileMap::get_entity_sheet);

    ClassDB::bind_method(D_METHOD("init_world_bubble", "playerPos", "is_square"), &FastTileMap::init_world_bubble, DEFVAL(true));
    ClassDB::bind_method(D_METHOD("update_visuals", "render_focus", "view_origin"), &FastTileMap::update_visuals);
    ClassDB::bind_method(D_METHOD("update_area", "area"), &FastTileMap::update_area);

    ClassDB::bind_method(D_METHOD("set_spacing", "spacing"), &FastTileMap::set_spacing);
    ClassDB::bind_method(D_METHOD("get_spacing"), &FastTileMap::get_spacing);
    ClassDB::bind_method(D_METHOD("get_cell_size"), &FastTileMap::get_cell_size);

    ClassDB::bind_method(D_METHOD("set_world_seed", "seed"), &FastTileMap::set_world_seed);
    ClassDB::bind_method(D_METHOD("get_world_seed"), &FastTileMap::get_world_seed);
    ADD_PROPERTY(PropertyInfo(Variant::INT, "world_seed"), "set_world_seed", "get_world_seed");

    ClassDB::bind_static_method("FastTileMap", D_METHOD("get_tile_size"), &FastTileMap::get_tile_size);
    ClassDB::bind_static_method("FastTileMap", D_METHOD("load_sprites", "sheets", "first_rows"), &FastTileMap::load_sprites);
    ClassDB::bind_static_method("FastTileMap", D_METHOD("set_sprite_size", "size"), &FastTileMap::set_sprite_size);
    ClassDB::bind_static_method("FastTileMap", D_METHOD("set_entity_size", "size"), &FastTileMap::set_entity_size);
    ClassDB::bind_static_method("FastTileMap", D_METHOD("get_sprite_size"), &FastTileMap::get_sprite_size);
    ClassDB::bind_static_method("FastTileMap", D_METHOD("set_autotile_enabled", "enabled"), &FastTileMap::set_autotile_enabled);
    ClassDB::bind_static_method("FastTileMap", D_METHOD("get_sprite_region", "atlas"), &FastTileMap::get_sprite_region);
    ClassDB::bind_static_method("FastTileMap", D_METHOD("get_entity_region", "atlas"), &FastTileMap::get_entity_region);
    ClassDB::bind_static_method("FastTileMap", D_METHOD("get_entity_rect", "corner"), &FastTileMap::get_entity_rect);
    ClassDB::bind_static_method("FastTileMap", D_METHOD("find_sprite", "section", "name"), &FastTileMap::find_sprite);
    ClassDB::bind_method(D_METHOD("set_world_bubble_size", "size"), &FastTileMap::set_world_bubble_size);
    ClassDB::bind_method(D_METHOD("get_world_bubble_size"), &FastTileMap::get_world_bubble_size);
    ClassDB::bind_method(D_METHOD("get_world_bubble_radius"), &FastTileMap::get_world_bubble_radius);

    ClassDB::bind_method(D_METHOD("set_occlusion_enabled", "enabled"), &FastTileMap::set_occlusion_enabled);
    ClassDB::bind_method(D_METHOD("is_occlusion_enabled"), &FastTileMap::is_occlusion_enabled);
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "occlusion_enabled"), "set_occlusion_enabled", "is_occlusion_enabled");

    ClassDB::bind_method(D_METHOD("set_show_items", "enabled"), &FastTileMap::set_show_items);
    ClassDB::bind_method(D_METHOD("get_show_items"), &FastTileMap::get_show_items);
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "show_items"), "set_show_items", "get_show_items");

    ClassDB::bind_method(D_METHOD("set_show_entities", "enabled"), &FastTileMap::set_show_entities);
    ClassDB::bind_method(D_METHOD("get_show_entities"), &FastTileMap::get_show_entities);
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "show_entities"), "set_show_entities", "get_show_entities");
}

FastTileMap::FastTileMap() {
}

FastTileMap::~FastTileMap() {
    free_canvas_items();
}

void FastTileMap::free_canvas_items() {
    RenderingServer* rs = RenderingServer::get_singleton();
    for (auto& rids : tile_rids) {
        for (auto& pair : rids) rs->free_rid(pair.second);
        rids.clear();
    }
    for (auto& pair : entity_rids) rs->free_rid(pair.second);
    entity_rids.clear();
}

void FastTileMap::set_tilesheet(const Ref<Texture2D>& texture) {
    tilesheet = texture;
    wall_shadows = SpriteList::find_all("ui", "wall_shadow");
    if (has_rendered) update_visuals(last_render_focus, last_view_origin);
}

void FastTileMap::load_sprites(const Dictionary& p_sheets, const Dictionary& p_first_rows) {
    SpriteList::load(p_sheets, p_first_rows);
    if (TileDb* tile_db = TileDb::get_singleton()) tile_db->refresh_sprites();
    if (ItemDb* item_db = ItemDb::get_singleton()) item_db->refresh_sprites();
    if (RaceDb* race_db = RaceDb::get_singleton()) race_db->refresh_sprites();
}

void FastTileMap::set_sprite_size(int p_size) {
    if (p_size > 0) TilesheetLayout::sprite_size = p_size;
}

void FastTileMap::set_entity_size(int p_size) {
    if (p_size > 0) TilesheetLayout::entity_size = p_size;
}

int FastTileMap::get_sprite_size() {
    return TilesheetLayout::sprite_size;
}

Rect2 FastTileMap::get_sprite_region(const Vector2i& p_atlas) {
    return TilesheetLayout::sprite_region(p_atlas);
}

Rect2 FastTileMap::get_entity_region(const Vector2i& p_atlas) {
    return TilesheetLayout::entity_region(p_atlas);
}

Rect2 FastTileMap::get_entity_rect(const Vector2& p_corner) {
    const float size = static_cast<float>(TILE_SIZE) * TilesheetLayout::entity_size / TilesheetLayout::sprite_size;
    const float spare = size - TILE_SIZE;
    return Rect2(p_corner - Vector2(spare / 2, spare), Vector2(size, size));
}

Vector2i FastTileMap::find_sprite(const String& p_section, const String& p_name) {
    return SpriteList::find(p_section, p_name);
}

Ref<Texture2D> FastTileMap::get_tilesheet() const {
    return tilesheet;
}

void FastTileMap::set_world_bubble_size(int p_size) {
    world_bubble_size = p_size;
    world_bubble_radius = p_size / 2;
    if (bubble_source) {
        bubble_source->set_active_radius(world_bubble_radius);
        bubble_source->set_player_vision_radius(world_bubble_radius);
    }
}

void FastTileMap::init_world_bubble(const Vector2i& playerPos, bool is_square) {
    RenderingServer* rs = RenderingServer::get_singleton();
    RID parent_rid = get_canvas_item();

    free_canvas_items();

    CellArea render_area = is_square
        ? CellArea::square(Vector2i(), 0, world_bubble_radius)
        : CellArea::circle(Vector2i(), 0, world_bubble_radius);

    for (uint64_t offset_key : render_area.offset_keys()) {
        // Lower rows on top, so tall tiles cover what is behind them, and people on top of the tiles of their row
        const int draw_index = 2 * (WorldCoords::unpack_coords(offset_key).y - world_bubble_radius);
        for (int l = 0; l < LAYER_MAX; l++) {
            RID tile_rid = rs->canvas_item_create();
            rs->canvas_item_set_parent(tile_rid, parent_rid);
            rs->canvas_item_set_z_index(tile_rid, LAYER_PROPS[l].z_index);
            rs->canvas_item_set_draw_index(tile_rid, draw_index);
            tile_rids[l][offset_key] = tile_rid;
        }
        const RID entity_rid = rs->canvas_item_create();
        rs->canvas_item_set_parent(entity_rid, parent_rid);
        rs->canvas_item_set_z_index(entity_rid, LAYER_PROPS[LAYER_TILE].z_index);
        rs->canvas_item_set_draw_index(entity_rid, draw_index + 1);
        entity_rids[offset_key] = entity_rid;
    }
}

std::vector<uint64_t> FastTileMap::get_render_offset_keys() const {
    std::vector<uint64_t> offset_keys;
    offset_keys.reserve(tile_rids[LAYER_TILE].size());
    for (const auto& pair : tile_rids[LAYER_TILE]) {
        offset_keys.push_back(pair.first);
    }
    return offset_keys;
}

void FastTileMap::update_visuals(const Vector2i& render_focus, const Vector2i& view_origin) {
    if (!tilesheet.is_valid() || !bubble_source) return;

    last_render_focus = render_focus;
    last_view_origin = view_origin;
    has_rendered = true;

    const std::vector<uint64_t> offset_keys = get_render_offset_keys();
    draw_cells(offset_keys, bubble_source->build_snapshot(render_focus, view_origin, offset_keys, occlusion_enabled));
}

void FastTileMap::update_area(const Rect2i& p_area) {
    if (!tilesheet.is_valid() || !bubble_source || !has_rendered) return;

    // The squares next to a changed one may join up with it, and are drawn by what is next to them in turn
    const auto offset_keys_around = [&](int p_margin) {
        std::vector<uint64_t> keys;
        const Rect2i cells = p_area.grow(p_margin);
        for (int y = cells.position.y; y < cells.get_end().y; y++) {
            for (int x = cells.position.x; x < cells.get_end().x; x++) {
                const uint64_t key = WorldCoords::pack_coords(x - last_render_focus.x, y - last_render_focus.y);
                if (tile_rids[LAYER_TILE].count(key)) keys.push_back(key);
            }
        }
        return keys;
    };
    draw_cells(offset_keys_around(1), bubble_source->build_snapshot(last_render_focus, last_view_origin, offset_keys_around(2), occlusion_enabled));
}

void FastTileMap::draw_cells(const std::vector<uint64_t>& p_offset_keys, const WorldBubble::BubbleSnapshot& snapshot) {
    const Vector2i render_focus = last_render_focus;
    RenderingServer* rs = RenderingServer::get_singleton();
    RID texture_rid = tilesheet->get_rid();
    TileDb* tile_db = TileDb::get_singleton();
    ItemDb* item_db = ItemDb::get_singleton();
    if (!tile_db || !item_db) return;

    for (int l = 0; l < LAYER_MAX; l++) {
        const LayerProperties& props = LAYER_PROPS[l];
        for (const uint64_t offset_key : p_offset_keys) {
            const RID tile_rid = tile_rids[l].at(offset_key);
            Vector2i offset = WorldCoords::unpack_coords(offset_key);
            int ox = offset.x;
            int oy = offset.y;
            if (l == LAYER_TILE) rs->canvas_item_clear(entity_rids.at(offset_key));

            auto snap_it = snapshot.cells[l].find(offset_key);
            if (snap_it == snapshot.cells[l].end()) {
                rs->canvas_item_clear(tile_rid);
                continue;
            }

            const WorldBubble::CellVisual& visual = snap_it->second;
            bool used_below_tile = false;

            if (visual.draw_item && show_items) {
                // The tile goes underneath, for tilesets with see-through item sprites.
                if (!visual.tile.empty()) {
                    update_tile_at(ox, oy, render_focus, visual.tile, snapshot.cells[l], rs, texture_rid, tile_db, (Layer)l);
                } else {
                    rs->canvas_item_clear(tile_rid);
                }
                draw_item_at(ox, oy, visual.item_id, rs, texture_rid, item_db, (Layer)l);
            } else if (visual.draw_overlay) {
                rs->canvas_item_clear(tile_rid);
                rs->canvas_item_add_texture_rect_region(
                    tile_rid,
                    Rect2(ox * get_cell_size(), oy * get_cell_size(), TILE_SIZE, TILE_SIZE),
                    texture_rid,
                    TilesheetLayout::sprite_region(Vector2i(visual.overlay_atlas_x, visual.overlay_atlas_y))
                );
            } else if (l == LAYER_TILE && visual.draw_below_tile) {
                draw_below_tile_at(ox, oy, render_focus, visual.below_tile, visual.below_depth, snapshot.cells[l], rs, texture_rid, tile_db);
                used_below_tile = true;
            } else if (!visual.tile.empty()) {
                update_tile_at(ox, oy, render_focus, visual.tile, snapshot.cells[l], rs, texture_rid, tile_db, (Layer)l);
            } else {
                rs->canvas_item_clear(tile_rid);
            }

            if (l == LAYER_TILE && visual.entity_sprite_id != 0 && show_entities && entity_sheet.is_valid()) {
                draw_entity_at(ox, oy, visual, rs);
            }

            Color shade(1, 1, 1);
            if (l == LAYER_INDICATOR && visual.draw_overlay) {
                shade = visual.overlay_color;
            } else if (used_below_tile) {
                shade = occlusion_enabled && visual.occluded ? props.seen_modulation : modulation_for_light_level(visual.light_level);
            } else if (occlusion_enabled) {
                if (!visual.occluded) {
                    shade = modulation_for_light_level(visual.light_level);
                } else {
                    shade = visual.seen ? props.seen_modulation : props.hidden_modulation;
                }
            }
            rs->canvas_item_set_modulate(tile_rid, shade);
            if (l == LAYER_TILE) rs->canvas_item_set_modulate(entity_rids.at(offset_key), shade);
        }
    }
}

void FastTileMap::draw_entity_at(int ox, int oy, const WorldBubble::CellVisual& visual, RenderingServer* rs) {
    const RID entity_rid = entity_rids.at(WorldCoords::pack_coords(ox, oy));
    const Rect2 cell(ox * get_cell_size(), oy * get_cell_size(), TILE_SIZE, TILE_SIZE);
    if (visual.entity_mark.a > 0.0f) rs->canvas_item_add_rect(entity_rid, cell, visual.entity_mark);

    Rect2 rect = get_entity_rect(cell.position);
    // Sprites look to the left. A negative width mirrors them in place.
    if (visual.entity_faces_right && !visual.entity_downed) rect.size.x = -rect.size.x;

    const auto draw = [&](const Vector2i& p_atlas, bool p_on_its_side) {
        rs->canvas_item_add_texture_rect_region(entity_rid, rect, entity_sheet->get_rid(), TilesheetLayout::entity_region(p_atlas), Color(1, 1, 1), p_on_its_side);
    };
    if (!visual.entity_layers) {
        draw(Vector2i(visual.entity_atlas_x, visual.entity_atlas_y), false);
        return;
    }
    // Downed people are drawn on their side, with the feet to the right
    if (visual.entity_downed) {
        const Vector2 above = cell.position - rect.position;
        rect.position = cell.position - Vector2(above.y, above.x);
    }
    for (const Vector2i& layer : *visual.entity_layers) draw(layer, visual.entity_downed);
}

void FastTileMap::draw_item_at(int ox, int oy, uint16_t item_id, RenderingServer* rs, RID texture_rid, ItemDb* item_db, Layer p_layer) {
    uint64_t offset_key = WorldCoords::pack_coords(ox, oy);
    auto it_rid = tile_rids[p_layer].find(offset_key);
    if (it_rid == tile_rids[p_layer].end()) return;

    RID tile_rid = it_rid->second;
    const ItemInfo* info = item_db->get_item_info(item_id);
    if (!info) return;

    const Vector2i atlas = info->atlas;

    rs->canvas_item_add_texture_rect_region(
        tile_rid,
        Rect2(ox * get_cell_size(), oy * get_cell_size(), TILE_SIZE, TILE_SIZE),
        texture_rid,
        TilesheetLayout::sprite_region(atlas)
    );
}

Vector2i FastTileMap::_pick_sprite(const TileInfo* info, int ox, int oy, const Vector2i& render_focus, int depth, const WorldBubble::CellVisuals& cells, TileDb* tile_db) const {
    if (!info || info->atlas_variants.empty()) return Vector2i();

    if (!info->faces.empty()) {
        if (!autotile_enabled || info->atlas_variants.size() != 4) return info->atlas_variants[0];
        const Vector2i sides[] = { Vector2i(0, 1), Vector2i(-1, 0), Vector2i(0, -1), Vector2i(1, 0) };
        for (int i = 0; i < 4; i++) {
            const bool faced = either(tile_at(cells, ox + sides[i].x, oy + sides[i].y, depth), tile_db, [&](const TileInfo& other) {
                return std::find(info->faces.begin(), info->faces.end(), other.joins) != info->faces.end();
            });
            if (faced) return info->atlas_variants[i];
        }
        return info->atlas_variants[0];
    }

    const uint32_t variant_idx = _get_variant_index(ox + render_focus.x, oy + render_focus.y - depth, info->atlas_variants.size());
    Vector2i atlas = info->atlas_variants[variant_idx];
    if (autotile_enabled && info->autotile) {
        const auto joins = [&](int x, int y) {
            const TileCell other = tile_at(cells, x, y, depth);
            if (other.empty()) return info->joins_unseen;
            return info->joins != 0 && either(other, tile_db, [&](const TileInfo& tile) { return tile.joins == info->joins; });
        };
        static constexpr int ALL_SIDES = SIDE_NORTH + SIDE_EAST + SIDE_SOUTH + SIDE_WEST;
        int sides = 0;
        if (joins(ox, oy - 1)) sides += SIDE_NORTH;
        if (joins(ox + 1, oy)) sides += SIDE_EAST;
        if (joins(ox, oy + 1)) sides += SIDE_SOUTH;
        if (joins(ox - 1, oy)) sides += SIDE_WEST;
        if (sides == ALL_SIDES) atlas = info->atlas_variants[0]; // solid mass reads best without variety
        atlas.x += sides;
    }
    return atlas;
}

void FastTileMap::_draw_tile(RID tile_rid, const TileCell& tile, int ox, int oy, const Vector2i& render_focus, int depth, const WorldBubble::CellVisuals& cells, RenderingServer* rs, RID texture_rid, TileDb* tile_db) const {
    const auto draw = [&](const Vector2i& atlas, int y) {
        rs->canvas_item_add_texture_rect_region(
            tile_rid,
            Rect2(ox * get_cell_size(), y * get_cell_size(), TILE_SIZE, TILE_SIZE),
            texture_rid,
            TilesheetLayout::sprite_region(atlas)
        );
    };

    const TileInfo* ground = tile.ground != 0 ? tile_db->get_tile_info(tile.ground) : nullptr;
    const TileInfo* object = tile.object != 0 ? tile_db->get_tile_info(tile.object) : nullptr;
    const auto sprite = [&](const TileInfo* info) { return _pick_sprite(info, ox, oy, render_focus, depth, cells, tile_db); };
    if (!autotile_enabled) {
        draw(sprite(object ? object : ground), oy);
        return;
    }

    if (ground) draw(sprite(ground), oy);

    const auto casts_shadow = [](const TileInfo& info) { return info.casts_shadow; };
    if (!either(tile, tile_db, casts_shadow)) {
        const int shadow = (either(tile_at(cells, ox, oy - 1, depth), tile_db, casts_shadow) ? 1 : 0) +
            (either(tile_at(cells, ox - 1, oy, depth), tile_db, casts_shadow) ? 2 : 0);
        if (shadow != 0 && wall_shadows.size() == 3) draw(wall_shadows[shadow - 1], oy);
    }

    if (object) draw(sprite(object), oy);

    // Tiles in full darkness are drawn black, which would blot out the tile behind
    const TileInfo* top = object ? object : ground;
    const auto cell = cells.find(WorldCoords::pack_coords(ox, oy));
    if (top && top->tall && depth == 0 && cell != cells.end() && cell->second.light_level != LightLevel::Blank) {
        draw(sprite(top) - Vector2i(0, 1), oy - 1);
    }
}

void FastTileMap::draw_below_tile_at(int ox, int oy, const Vector2i& render_focus, const TileCell& tile, int depth, const WorldBubble::CellVisuals& cells, RenderingServer* rs, RID texture_rid, TileDb* tile_db) {
    uint64_t offset_key = WorldCoords::pack_coords(ox, oy);
    auto it_rid = tile_rids[LAYER_TILE].find(offset_key);
    if (it_rid == tile_rids[LAYER_TILE].end()) return;

    RID tile_rid = it_rid->second;
    rs->canvas_item_clear(tile_rid);
    _draw_tile(tile_rid, tile, ox, oy, render_focus, depth, cells, rs, texture_rid, tile_db);

    float overlay_alpha = 0.18f + 0.08f * static_cast<float>(depth - 1);
    if (overlay_alpha > 0.48f) overlay_alpha = 0.48f;
    rs->canvas_item_add_rect(
        tile_rid,
        Rect2(ox * get_cell_size(), oy * get_cell_size(), TILE_SIZE, TILE_SIZE),
        Color(1.0f, 1.0f, 1.0f, overlay_alpha)
    );
}

void FastTileMap::update_tile_at(int ox, int oy, const Vector2i& render_focus, const TileCell& tile, const WorldBubble::CellVisuals& cells, RenderingServer* rs, RID texture_rid, TileDb* tile_db, Layer p_layer) {
    uint64_t offset_key = WorldCoords::pack_coords(ox, oy);
    auto it_rid = tile_rids[p_layer].find(offset_key);
    if (it_rid == tile_rids[p_layer].end()) return;

    RID tile_rid = it_rid->second;
    rs->canvas_item_clear(tile_rid);
    _draw_tile(tile_rid, tile, ox, oy, render_focus, 0, cells, rs, texture_rid, tile_db);
}

void FastTileMap::_process(double delta) {
    if (!bubble_source || !has_rendered) return;
    if (!bubble_source->has_timed_overlays()) return;

    bubble_source->tick_overlays(static_cast<float>(delta));
    update_visuals(last_render_focus, last_view_origin);
}

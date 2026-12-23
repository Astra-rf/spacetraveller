#include "fast_map_renderer.h"
#include "data/chunk_db.h"
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/core/class_db.hpp>

using namespace godot;

void FastMapRenderer::_bind_methods() {
    ClassDB::bind_method(D_METHOD("clear"), &FastMapRenderer::clear);
    ClassDB::bind_method(D_METHOD("set_region", "region", "chunks"), &FastMapRenderer::set_region);
    ClassDB::bind_method(D_METHOD("has_region", "region"), &FastMapRenderer::has_region);
    ClassDB::bind_method(D_METHOD("set_region_fog", "region", "known"), &FastMapRenderer::set_region_fog);
    ClassDB::bind_method(D_METHOD("set_fog_visible", "visible"), &FastMapRenderer::set_fog_visible);
    ClassDB::bind_static_method("FastMapRenderer", D_METHOD("get_tile_size"), &FastMapRenderer::get_tile_size);
}

FastMapRenderer::FastMapRenderer() = default;

FastMapRenderer::~FastMapRenderer() {
    clear();
}

void FastMapRenderer::clear() {
    RenderingServer* rs = RenderingServer::get_singleton();
    if (rs) {
        for (const auto& pair : regions) {
            rs->free_rid(pair.second.rid);
            if (pair.second.fog_rid.is_valid()) rs->free_rid(pair.second.fog_rid);
        }
    }
    regions.clear();
}

void FastMapRenderer::set_region(const Vector2i& p_region, const PackedInt32Array& p_chunks) {
    RenderingServer* rs = RenderingServer::get_singleton();
    const ChunkDb* chunk_db = ChunkDb::get_singleton();
    const int size = WorldCoords::REGION_SIZE;
    if (!rs || !chunk_db || p_chunks.size() != size * size) return;

    PackedByteArray pixels;
    pixels.resize(size * size * 3);
    uint8_t* out = pixels.ptrw();
    for (int i = 0; i < size * size; i++) {
        const ChunkInfo* info = chunk_db->get_chunk_info(static_cast<uint16_t>(p_chunks[i] & WorldCoords::ID_MASK));
        const Color c = info ? info->map_color : Color();
        out[i * 3] = static_cast<uint8_t>(c.get_r8());
        out[i * 3 + 1] = static_cast<uint8_t>(c.get_g8());
        out[i * 3 + 2] = static_cast<uint8_t>(c.get_b8());
    }

    auto [it, added] = regions.try_emplace(WorldCoords::pack_coords(p_region.x, p_region.y));
    DrawnRegion& region = it->second;
    if (added) {
        region.rid = rs->canvas_item_create();
        rs->canvas_item_set_parent(region.rid, get_canvas_item());
        rs->canvas_item_set_default_texture_filter(region.rid, RenderingServer::CANVAS_ITEM_TEXTURE_FILTER_NEAREST);
    }
    region.texture = ImageTexture::create_from_image(Image::create_from_data(size, size, false, Image::FORMAT_RGB8, pixels));
    rs->canvas_item_clear(region.rid);
    rs->canvas_item_add_texture_rect(region.rid, region_rect(p_region), region.texture->get_rid());
}

Rect2 FastMapRenderer::region_rect(const Vector2i& p_region) const {
    const int side = WorldCoords::REGION_SIZE * TILE_SIZE;
    return Rect2(p_region.x * side, p_region.y * side, side, side);
}

void FastMapRenderer::set_region_fog(const Vector2i& p_region, const PackedByteArray& p_known) {
    static const Color FOG(0.08, 0.09, 0.1);
    RenderingServer* rs = RenderingServer::get_singleton();
    const int size = WorldCoords::REGION_SIZE;
    const auto it = regions.find(WorldCoords::pack_coords(p_region.x, p_region.y));
    if (!rs || it == regions.end() || p_known.size() != size * size) return;

    PackedByteArray pixels;
    pixels.resize(size * size * 4);
    uint8_t* out = pixels.ptrw();
    const uint8_t* known = p_known.ptr();
    for (int i = 0; i < size * size; i++) {
        out[i * 4] = static_cast<uint8_t>(FOG.get_r8());
        out[i * 4 + 1] = static_cast<uint8_t>(FOG.get_g8());
        out[i * 4 + 2] = static_cast<uint8_t>(FOG.get_b8());
        out[i * 4 + 3] = known[i] ? 0 : 255;
    }
    const Ref<Image> image = Image::create_from_data(size, size, false, Image::FORMAT_RGBA8, pixels);

    DrawnRegion& region = it->second;
    if (region.fog.is_valid()) {
        region.fog->update(image);
        return;
    }
    region.fog = ImageTexture::create_from_image(image);
    region.fog_rid = rs->canvas_item_create();
    rs->canvas_item_set_parent(region.fog_rid, get_canvas_item());
    rs->canvas_item_set_z_index(region.fog_rid, 1);
    rs->canvas_item_set_default_texture_filter(region.fog_rid, RenderingServer::CANVAS_ITEM_TEXTURE_FILTER_NEAREST);
    rs->canvas_item_set_visible(region.fog_rid, fog_visible);
    rs->canvas_item_add_texture_rect(region.fog_rid, region_rect(p_region), region.fog->get_rid());
}

void FastMapRenderer::set_fog_visible(bool p_visible) {
    fog_visible = p_visible;
    RenderingServer* rs = RenderingServer::get_singleton();
    if (!rs) return;
    for (const auto& pair : regions) {
        if (pair.second.fog_rid.is_valid()) rs->canvas_item_set_visible(pair.second.fog_rid, p_visible);
    }
}

bool FastMapRenderer::has_region(const Vector2i& p_region) const {
    return regions.count(WorldCoords::pack_coords(p_region.x, p_region.y)) > 0;
}

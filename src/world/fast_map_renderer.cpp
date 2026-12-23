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
    rs->canvas_item_add_texture_rect(
        region.rid,
        Rect2(p_region.x * size * TILE_SIZE, p_region.y * size * TILE_SIZE, size * TILE_SIZE, size * TILE_SIZE),
        region.texture->get_rid()
    );
}

bool FastMapRenderer::has_region(const Vector2i& p_region) const {
    return regions.count(WorldCoords::pack_coords(p_region.x, p_region.y)) > 0;
}

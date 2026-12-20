extends Node

## The tilesets the player can choose from, listed in data/tilesets/tilesets.json.
##
## data/tilesets/sprites.json says which column and row each sprite is in, by the id
## of the tile, item, creature or map square. Every sheet has the same layout, with a
## 1 pixel gap around each sprite. "size" is the width and height of one sprite.
## Sprites are drawn at the same size on screen whatever their size on the sheet.

signal changed

const LIST_PATH := "res://data/tilesets/tilesets.json"

var list: Array = []
var texture: Texture2D
# Cameras multiply their zoom by this, so every sprite pixel covers a whole number of screen pixels.
var zoom_scale := 1.0

const NORMAL_TILE_PIXELS := 24.0

func _init() -> void:
	var parsed = JSON.parse_string(FileAccess.get_file_as_string(LIST_PATH))
	if parsed is Array:
		list = parsed
	else:
		push_error("Could not read the list of tilesets: " + LIST_PATH)

func get_names() -> Array:
	return list.map(func(t): return "%s %dx%d" % [t.name, t.size, t.size])

func apply(index: int) -> void:
	var tileset: Dictionary = list[index]
	var new_texture := load(tileset.image) as Texture2D
	if not new_texture:
		push_error("Could not load the image of tileset " + str(tileset.name))
		return
	var size := int(tileset.size)
	if (new_texture.get_width() - 1) % (size + 1) != 0:
		push_warning("Tileset %s does not fit a grid of %dx%d sprites with 1 pixel gaps." % [tileset.name, size, size])
	texture = new_texture
	zoom_scale = ceilf(NORMAL_TILE_PIXELS / size) * size / NORMAL_TILE_PIXELS
	FastTileMap.set_sprite_size(size)
	FastTileMap.set_autotile_enabled(tileset.get("autotile", false))
	changed.emit()

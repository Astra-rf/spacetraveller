extends Node

## The tilesets the player can choose from, listed in gfx/tilesets/tilesets.json.
##
## Each one is a folder of sheets ("tiles", "objects", "autotiles", "entities", "items",
## "ui") with a sprites.json that says which column and row of its sheet each sprite is in.
## The sheets are joined into one texture when the tileset is chosen, and "entities" into another.
## "size" is the width and height of one sprite; there is a 1 pixel gap around each.
## Sprites are drawn at the same size on screen whatever their size on the sheet.
##
## Creatures can have larger frames than the rest, of "entity_size", to leave room around the body.
##
## A tileset with "humanoid" has a folder of that name, which draws people in layers:
## "hat_back", "hair_back", "body", "clothing", "hair", "beard", "eyes" and "hat". Hair that has
## to look different under a hat has a second frame, such as "wolf_cut_mage", which is empty if
## the hat hides it. Hats can have one for a style of hair: "maid_high_bun".
## colors.json lists the sheets that come in several colors. They are drawn in one set of
## colors, which is swapped for each of the others.

signal changed

const FOLDER := "res://gfx/tilesets/"
const LIST_PATH := FOLDER + "tilesets.json"
const NORMAL_TILE_PIXELS := 24.0

var list: Array = []
var texture: Texture2D
var entity_texture: Texture2D
# Cameras multiply their zoom by this, so every sprite pixel covers a whole number of screen pixels.
var zoom_scale := 1.0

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
	var folder: String = FOLDER + tileset.folder
	var sprites = JSON.parse_string(FileAccess.get_file_as_string(folder + "/sprites.json"))
	if not sprites is Dictionary:
		push_error("Could not read the sprites of tileset " + str(tileset.name))
		return
	var size := int(tileset.size)
	var entity_size := int(tileset.get("entity_size", size))
	var first_rows := {}
	var sheets := _load_sheets(folder, sprites)
	var entity_sheets := { "entities": sheets.entities }
	sheets.erase("entities")
	if tileset.get("humanoid", false):
		folder += "/humanoid"
		var people: Dictionary = JSON.parse_string(FileAccess.get_file_as_string(folder + "/sprites.json"))
		entity_sheets.merge(_load_sheets(folder, people))
		_add_colors(entity_sheets, people, JSON.parse_string(FileAccess.get_file_as_string(folder + "/colors.json")))
		sprites.merge(people)
	texture = _join_sheets(sheets, size + 1, first_rows)
	entity_texture = _join_sheets(entity_sheets, entity_size + 1, first_rows)
	zoom_scale = ceilf(NORMAL_TILE_PIXELS / size) * size / NORMAL_TILE_PIXELS
	FastTileMap.set_sprite_size(size)
	FastTileMap.set_entity_size(entity_size)
	FastTileMap.set_autotile_enabled(tileset.get("autotile", false))
	FastTileMap.load_sprites(sprites, first_rows)
	changed.emit()

func _load_sheets(folder: String, sprites: Dictionary) -> Dictionary:
	var sheets := {}
	for sheet in sprites:
		var image := (load("%s/%s.png" % [folder, sheet]) as Texture2D).get_image()
		image.convert(Image.FORMAT_RGBA8)
		sheets[sheet] = image
	return sheets

# Adds a copy of a sheet in each of its colors, such as "hair_brown" for "hair".
func _add_colors(sheets: Dictionary, sprites: Dictionary, color_sets: Array) -> void:
	for color_set in color_sets:
		for sheet in color_set.sheets:
			for color in color_set.colors:
				sheets[sheet + "_" + color] = _recolor(sheets[sheet], color_set.drawn, color_set.colors[color])
				sprites[sheet + "_" + color] = sprites[sheet]

func _recolor(image: Image, from: Array, to: Array) -> Image:
	var swaps := {}
	for i in from.size():
		swaps[Color.html(from[i]).to_abgr32()] = Color.html(to[i]).to_abgr32()
	var pixels := image.get_data().to_int32_array()
	for i in pixels.size():
		pixels[i] = swaps.get(pixels[i] & 0xFFFFFFFF, pixels[i])
	return Image.create_from_data(image.get_width(), image.get_height(), false, Image.FORMAT_RGBA8, pixels.to_byte_array())

# Puts the sheets under each other, and notes the row each one starts at.
func _join_sheets(sheets: Dictionary, pitch: int, first_rows: Dictionary) -> Texture2D:
	var width := 0
	var rows := 0
	for sheet in sheets:
		var size: Vector2i = sheets[sheet].get_size() - Vector2i.ONE
		if size % pitch != Vector2i.ZERO:
			push_warning("The sheet %s does not fit a grid of %d pixel sprites with 1 pixel gaps." % [sheet, pitch - 1])
		first_rows[sheet] = rows
		width = maxi(width, size.x + 1)
		rows += size.y / pitch
	var joined := Image.create_empty(width, rows * pitch + 1, false, Image.FORMAT_RGBA8)
	for sheet in sheets:
		joined.blit_rect(sheets[sheet], Rect2i(Vector2i.ZERO, sheets[sheet].get_size()), Vector2i(0, first_rows[sheet] * pitch))
	return ImageTexture.create_from_image(joined)

extends Control

## A person in separate pieces. Each piece has the colour of how badly it is hurt.

# One white shape for each region, side by side.
const SHEET := preload("res://gfx/health/body.png")
const REGIONS: Array[String] = ["head", "neck", "torso", "left_arm", "right_arm", "left_hand", "right_hand",
	"left_leg", "right_leg", "left_foot", "right_foot"]
# How many screen pixels wide each pixel of the doll is. A small window can make it less.
const PIXEL_SIZE := 3

const MAIN_PARTS := {"head": "head", "neck": "neck", "torso": "torso", "arm": "arm", "hand": "hand", "leg": "leg", "foot": "foot"}
# Too small to be drawn, so they show on what they belong to.
const SMALL_PARTS: Array[String] = ["finger", "toe", "eye", "nose", "mouth", "ear"]

const Figure := preload("res://src/ui/character_figure.gd")
const COLOR_HEALTHY := Color("e3eae8")
const COLOR_LIGHTLY_HURT := Color("ecd27a")
const COLOR_HURT := Color("de8c34")
# However bad a small part is, what it belongs to gets no worse than this.
const SMALL_PART_LOWEST := 0.5

# The worst health shown on each region. Below 0 is lost.
var _health := {}

# From white over yellow and orange to red.
static func health_color(health: float) -> Color:
	if health >= 0.75:
		return COLOR_LIGHTLY_HURT.lerp(COLOR_HEALTHY, (health - 0.75) / 0.25)
	if health >= 0.5:
		return COLOR_HURT.lerp(COLOR_LIGHTLY_HURT, (health - 0.5) / 0.25)
	return Figure.COLOR_BADLY_HURT.lerp(COLOR_HURT, clampf((health - 0.1) / 0.4, 0.0, 1.0))

func show_parts(parts: Array) -> void:
	_health.clear()
	var regions: Array[String] = []
	var missing: Array[bool] = []
	var counts := {}
	for part in parts:
		var type := str(part["type_id"])
		var parent := int(part["parent_index"])
		var occurrence: int = counts.get(type, 0)
		counts[type] = occurrence + 1
		var region: String = MAIN_PARTS.get(type, "")
		if type == "arm" or type == "leg":
			region = ("left_" if occurrence == 0 else "right_") + type
		elif type == "hand" or type == "foot":
			region = regions[parent].get_slice("_", 0) + "_" + type
		elif type in SMALL_PARTS:
			region = regions[parent]
		regions.append(region)

		var integrity := float(part["integrity"])
		missing.append(integrity <= 0.0 or (parent >= 0 and missing[parent]))
		var health := -1.0 if missing[-1] else integrity
		if type in SMALL_PARTS:
			health = maxf(health, SMALL_PART_LOWEST)
		_health[region] = minf(_health.get(region, 1.0), health)
	queue_redraw()

func _draw() -> void:
	var cell := Vector2(SHEET.get_width() / float(REGIONS.size()), SHEET.get_height())
	var fit := floorf(minf(size.x / cell.x, size.y / cell.y))
	var drawn := cell * clampf(fit, 1.0, PIXEL_SIZE)
	var place := Rect2(((size - drawn) / 2.0).floor(), drawn)
	texture_filter = TEXTURE_FILTER_NEAREST
	for i in REGIONS.size():
		if _health.has(REGIONS[i]):
			var health: float = _health[REGIONS[i]]
			var color := Figure.COLOR_LOST if health < 0.0 else health_color(health)
			draw_texture_rect_region(SHEET, place, Rect2(Vector2(cell.x * i, 0.0), cell), color)

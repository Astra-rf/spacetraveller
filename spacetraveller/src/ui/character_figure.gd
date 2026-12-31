extends Control

## The character from the front. Its main parts change colour as they get hurt.

# One picture for each part, side by side.
const SHEET := preload("res://gfx/health/character.png")
const PARTS: Array[String] = ["head", "torso", "left_arm", "right_arm", "left_leg", "right_leg"]
const COLOR_HEALTHY := Color(0.89, 0.91, 0.93)
const COLOR_HURT := Color(0.87, 0.60, 0.24)
const COLOR_BADLY_HURT := Color(0.85, 0.24, 0.24)
const COLOR_LOST := Color(0.23, 0.26, 0.31)
# A part is badly hurt once less than this much of it is left.
const BADLY_HURT := 0.4

var _colors := {}

func show_parts(parts: Array) -> void:
	_colors.clear()
	for part in parts:
		_colors[part["id"]] = _part_color(float(part["integrity"]))
	queue_redraw()

func _get_minimum_size() -> Vector2:
	return _cell_size() * UiStyle.PIXEL

func _draw() -> void:
	var cell := _cell_size()
	var drawn := cell * UiStyle.PIXEL
	var place := Rect2(((size - drawn) / 2.0).floor(), drawn)
	for i in PARTS.size():
		if _colors.has(PARTS[i]):
			draw_texture_rect_region(SHEET, place, Rect2(Vector2(cell.x * i, 0.0), cell), _colors[PARTS[i]])

func _cell_size() -> Vector2:
	return Vector2(SHEET.get_width() / float(PARTS.size()), SHEET.get_height())

func _part_color(integrity: float) -> Color:
	if integrity <= 0.0:
		return COLOR_LOST
	if integrity < BADLY_HURT:
		return COLOR_BADLY_HURT
	return COLOR_HURT if integrity < 0.999 else COLOR_HEALTHY

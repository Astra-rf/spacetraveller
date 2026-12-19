extends Button

signal hovered

var _font_color: Variant = null
var _is_selected := false

func _ready() -> void:
	mouse_entered.connect(func(): hovered.emit())

func setup(_index: int, left: String, _right: String) -> void:
	text = left

func set_selected(is_selected: bool) -> void:
	theme_type_variation = &"ListButtonSelected" if is_selected else &"ListButton"
	_is_selected = is_selected
	_update_font_color()

func set_font_color(color: Color) -> void:
	_font_color = color
	_update_font_color()

## The tint only shows while the row is not selected: the selected row has its own colours.
func _update_font_color() -> void:
	for item in ["font_color", "font_hover_color", "font_pressed_color"]:
		if _font_color is Color and not _is_selected:
			add_theme_color_override(item, _font_color)
		else:
			remove_theme_color_override(item)

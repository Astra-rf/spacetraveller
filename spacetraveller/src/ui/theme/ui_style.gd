extends Node

## The look of the whole interface. The shapes and the font are the same in every
## style; a style only changes the colours listed in STYLES.
##
## Everything is written into the project theme, so controls follow a change on
## their own. Use a theme type variation (HeadingLabel, MutedLabel, ...) in scenes
## instead of a fixed colour. Code that has to pick a colour itself should read it
## from here and redraw on `changed`.

signal changed

## Colours: bg = window and screen background, inset = boxes and every other row,
## line = strong outlines, dim = faint outlines, sel/sel_text = the selected row.
## Append new styles at the end: the settings file stores the position in this list.
const STYLES: Array[Dictionary] = [
	{
		"name": "Ink",
		"bg": Color("0a0a0c"), "inset": Color("141417"),
		"line": Color("8c8c94"), "dim": Color("3a3a40"),
		"text": Color("dcdcd6"), "muted": Color("8a8a90"),
		"accent": Color("ffd23c"), "title": Color("ffd23c"),
		"sel": Color("ffd23c"), "sel_text": Color("0a0a0c"),
	},
	{
		"name": "Ink and Blackletter",
		"bg": Color("0a0a0c"), "inset": Color("16140f"),
		"line": Color("9a7a48"), "dim": Color("43382a"),
		"text": Color("e2dccb"), "muted": Color("968c7a"),
		"accent": Color("f0b848"), "title": Color("f0b848"),
		"sel": Color("f0b848"), "sel_text": Color("0a0a0c"),
	},
	{
		"name": "Stone",
		"bg": Color("1b2027"), "inset": Color("12161b"),
		"line": Color("6f7f90"), "dim": Color("313b47"),
		"text": Color("d8e0e6"), "muted": Color("8496a6"),
		"accent": Color("7fd0c0"), "title": Color("c9e6e0"),
		"sel": Color("3a5a66"), "sel_text": Color("ffffff"),
	},
]

## Everything drawn as pixels is drawn at twice its size, like the tiles.
const PIXEL := 2

## Window frame with notched corners: o = line, f = background.
const FRAME := [
	"..ooooooooo..",
	".offfffffffo.",
	"offfffffffffo",
	"offfffffffffo",
	"offfffffffffo",
	"offfffffffffo",
	"offfffffffffo",
	"offfffffffffo",
	"offfffffffffo",
	"offfffffffffo",
	"offfffffffffo",
	".offfffffffo.",
	"..ooooooooo..",
]

const CLOSE_ICON := [
	"oo...oo",
	"ooo.ooo",
	".ooooo.",
	"..ooo..",
	".ooooo.",
	"ooo.ooo",
	"oo...oo",
]

const TITLE_BAR_HEIGHT := 32
const FRAME_WIDTH := 12

var text: Color
## Between text and muted: labels that matter less than their value.
var soft: Color
var muted: Color
## Marks what is selected.
var accent: Color

var _index := -1
var _style: Dictionary = STYLES[0]

func _ready() -> void:
	apply(0)

func get_style_names() -> Array:
	return STYLES.map(func(style): return style.name)

func apply(index: int) -> void:
	index = clampi(index, 0, STYLES.size() - 1)
	if index == _index:
		return
	_index = index
	_style = STYLES[index]
	text = _style.text
	muted = _style.muted
	accent = _style.accent
	soft = text.lerp(muted, 0.5)
	# merge_with tells the controls about the change once instead of for every item.
	ThemeDB.get_project_theme().merge_with(_build_theme())
	changed.emit()

## The filled part of a ProgressBar whose colour depends on its value.
func bar_fill(color: Color) -> StyleBoxFlat:
	return _box(color, _style.dim)

func _build_theme() -> Theme:
	var theme := Theme.new()
	_add_text(theme)
	_add_panels(theme)
	_add_buttons(theme)
	_add_rows(theme)
	_add_tabs(theme)
	_add_windows(theme)
	_add_small_parts(theme)
	return theme

func _add_text(theme: Theme) -> void:
	theme.set_color("font_color", "Label", text)
	theme.set_color("default_color", "RichTextLabel", text)
	var label_colors := {
		"HeadingLabel": _style.title,
		"SoftLabel": soft,
		"MutedLabel": muted,
	}
	for variation in label_colors:
		theme.set_type_variation(variation, "Label")
		theme.set_color("font_color", variation, label_colors[variation])
	theme.set_type_variation("HeadingText", "RichTextLabel")
	theme.set_color("default_color", "HeadingText", _style.title)
	theme.set_stylebox("panel", "TooltipPanel", _box(_style.inset, _style.line, 8, 4))
	theme.set_color("font_color", "TooltipLabel", text)

func _add_panels(theme: Theme) -> void:
	for type in ["PanelContainer", "Panel"]:
		theme.set_stylebox("panel", type, _box(_style.inset, _style.dim, 4, 4))
	theme.set_type_variation("FramedPanel", "PanelContainer")
	theme.set_stylebox("panel", "FramedPanel", _frame())
	theme.set_type_variation("DialogPanel", "Panel")
	theme.set_stylebox("panel", "DialogPanel", _frame())
	theme.set_type_variation("Backdrop", "Panel")
	theme.set_stylebox("panel", "Backdrop", _box(_style.bg))

func _add_buttons(theme: Theme) -> void:
	_set_button(theme, "Button", _style.inset, _style.line, text, 10, 5)
	theme.set_stylebox("hover", "Button", _box(_style.dim, _style.line, 10, 5))
	theme.set_stylebox("disabled", "Button", _box(_style.inset, _style.dim, 10, 5))
	theme.set_color("font_disabled_color", "Button", muted)
	var focus := _box(_style.accent, _style.accent, 10, 5)
	focus.draw_center = false
	theme.set_stylebox("focus", "Button", focus)

	# A button in a list or dialog that the arrow keys move through.
	theme.set_type_variation("ListButton", "Button")
	_set_button(theme, "ListButton", _style.inset, _style.dim, text, 10, 5)
	theme.set_color("font_disabled_color", "ListButton", muted)
	theme.set_type_variation("ListButtonSelected", "Button")
	_set_button(theme, "ListButtonSelected", _style.sel, _style.sel, _style.sel_text, 10, 5)

func _add_rows(theme: Theme) -> void:
	var row_colors := {
		"RowEven": _style.inset,
		"RowOdd": _style.bg,
		"RowSelected": _style.sel,
	}
	for variation in row_colors:
		theme.set_type_variation(variation, "Button")
		_set_button(theme, variation, row_colors[variation], null, text, 0, 0)
	var padding := StyleBoxEmpty.new()
	_set_padding(padding, 8, 2)
	theme.set_type_variation("RowText", "RichTextLabel")
	theme.set_stylebox("normal", "RowText", padding)
	theme.set_type_variation("RowTextSelected", "RichTextLabel")
	theme.set_stylebox("normal", "RowTextSelected", padding)
	theme.set_color("default_color", "RowTextSelected", _style.sel_text)

func _add_tabs(theme: Theme) -> void:
	for type in ["TabContainer", "TabBar"]:
		theme.set_color("font_selected_color", type, _style.accent)
		theme.set_color("font_hovered_color", type, text)
		theme.set_color("font_unselected_color", type, muted)
		theme.set_color("font_disabled_color", type, _style.dim)
		var selected := _box(_style.inset, null, 14, 6)
		selected.border_color = _style.accent
		selected.border_width_bottom = PIXEL
		theme.set_stylebox("tab_selected", type, selected)
		theme.set_stylebox("tab_focus", type, StyleBoxEmpty.new())
		for state in ["tab_unselected", "tab_hovered", "tab_disabled"]:
			theme.set_stylebox(state, type, _box(_style.bg, null, 14, 6))
	theme.set_stylebox("tabbar_background", "TabContainer", _box(_style.bg))
	theme.set_stylebox("panel", "TabContainer", _frame())

func _add_windows(theme: Theme) -> void:
	var border := _frame()
	border.set_expand_margin_all(FRAME_WIDTH)
	border.expand_margin_top = TITLE_BAR_HEIGHT + 6
	theme.set_stylebox("embedded_border", "Window", border)
	theme.set_stylebox("embedded_unfocused_border", "Window", border)
	theme.set_color("title_color", "Window", _style.title)
	theme.set_constant("title_height", "Window", TITLE_BAR_HEIGHT)
	theme.set_icon("close", "Window", _pixel_art(CLOSE_ICON, {"o": _style.line}))
	theme.set_icon("close_pressed", "Window", _pixel_art(CLOSE_ICON, {"o": _style.accent}))

func _add_small_parts(theme: Theme) -> void:
	for state in ["normal", "focus", "read_only"]:
		theme.set_stylebox(state, "LineEdit", _box(_style.inset, _style.dim, 8, 4))
	theme.set_color("font_color", "LineEdit", text)
	theme.set_color("font_placeholder_color", "LineEdit", muted)
	theme.set_color("caret_color", "LineEdit", _style.accent)

	theme.set_stylebox("background", "ProgressBar", _box(_style.inset, _style.dim, 0, 5))
	theme.set_stylebox("fill", "ProgressBar", bar_fill(_style.accent))
	theme.set_color("font_color", "ProgressBar", text)

	for type in ["HSeparator", "VSeparator"]:
		var line := StyleBoxLine.new()
		line.color = _style.dim
		line.thickness = PIXEL
		line.vertical = type == "VSeparator"
		theme.set_stylebox("separator", type, line)

	for type in ["VScrollBar", "HScrollBar"]:
		theme.set_stylebox("scroll", type, _box(_style.inset, null, 4, 4))
		theme.set_stylebox("grabber", type, _box(_style.dim, null, 4, 4))
		theme.set_stylebox("grabber_highlight", type, _box(_style.line, null, 4, 4))
		theme.set_stylebox("grabber_pressed", type, _box(_style.accent, null, 4, 4))

func _set_button(theme: Theme, type: String, fill: Color, border: Variant, font: Color, pad_x: int, pad_y: int) -> void:
	for state in ["normal", "hover", "pressed", "disabled"]:
		theme.set_stylebox(state, type, _box(fill, border, pad_x, pad_y))
	theme.set_stylebox("focus", type, StyleBoxEmpty.new())
	for state in ["font_color", "font_hover_color", "font_pressed_color", "font_hover_pressed_color", "font_focus_color"]:
		theme.set_color(state, type, font)

func _box(fill: Color, border: Variant = null, pad_x := 0, pad_y := 0) -> StyleBoxFlat:
	var box := StyleBoxFlat.new()
	box.bg_color = fill
	box.anti_aliasing = false
	if border != null:
		box.border_color = border
		box.set_border_width_all(PIXEL)
	_set_padding(box, pad_x, pad_y)
	return box

func _set_padding(box: StyleBox, pad_x: int, pad_y: int) -> void:
	box.content_margin_left = pad_x
	box.content_margin_right = pad_x
	box.content_margin_top = pad_y
	box.content_margin_bottom = pad_y

func _frame() -> StyleBoxTexture:
	var box := StyleBoxTexture.new()
	box.texture = _pixel_art(FRAME, {"o": _style.line, "f": _style.bg})
	box.set_texture_margin_all(5 * PIXEL)
	_set_padding(box, FRAME_WIDTH, FRAME_WIDTH)
	return box

## Turns rows of letters into a picture. Letters without a colour are transparent.
func _pixel_art(rows: Array, colors: Dictionary) -> ImageTexture:
	var width: int = rows[0].length()
	var image := Image.create_empty(width, rows.size(), false, Image.FORMAT_RGBA8)
	for y in rows.size():
		for x in width:
			image.set_pixel(x, y, colors.get(rows[y][x], Color.TRANSPARENT))
	image.resize(width * PIXEL, rows.size() * PIXEL, Image.INTERPOLATE_NEAREST)
	return ImageTexture.create_from_image(image)

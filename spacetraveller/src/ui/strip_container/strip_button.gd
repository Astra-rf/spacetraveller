extends MarginContainer

signal hovered
signal pressed

@onready var button :Button = $Button
@onready var left_label :RichTextLabel = $HBoxContainer/Label1
@onready var right_label :RichTextLabel = $HBoxContainer/Label2

static var _color_tags := RegEx.create_from_string("\\[/?color[^\\]]*\\]")

var item_index : int = -1
var left_text: String = ""
var right_text: String = ""

var _is_selected := false
var _underline_left := false
var _underline_right := false

func _ready() -> void:
	button.mouse_entered.connect(_on_mouse_entered)
	button.pressed.connect(_on_button_pressed)

func setup(index: int, p_left: String, p_right: String):
	item_index = index
	left_text = p_left
	right_text = p_right
	_update_display()

func _update_display() -> void:
	_set_label(left_label, left_text, _underline_left)
	_set_label(right_label, right_text, _underline_right)
	if _is_selected:
		button.theme_type_variation = &"RowSelected"
	else:
		button.theme_type_variation = &"RowEven" if item_index % 2 == 0 else &"RowOdd"

func _set_label(label: RichTextLabel, text: String, underline: bool) -> void:
	label.theme_type_variation = &"RowTextSelected" if _is_selected else &"RowText"
	if _is_selected:
		# Coloured words would be hard to read on the selected row.
		text = _color_tags.sub(text, "", true)
	label.text = "[u]%s[/u]" % text if underline else text

func set_right_text(text: String) -> void:
	right_text = text
	_update_display()

func set_underline(left: bool, right: bool):
	_underline_left = left
	_underline_right = right
	_update_display()

func set_selected(is_selected: bool):
	var show_selected := is_selected and not button.disabled
	if show_selected == _is_selected:
		return
	_is_selected = show_selected
	_update_display()

func set_disabled(is_disabled: bool) -> void:
	button.disabled = is_disabled
	modulate = Color(0.55, 0.55, 0.55) if is_disabled else Color.WHITE
	if is_disabled:
		set_selected(false)

func _on_mouse_entered():
	hovered.emit()

func _on_button_pressed():
	pressed.emit()

extends Control
class_name PickerMark

## Lights up a picker button under the mouse, and outlines it while its entry is the selected one.

const OUTLINE_WIDTH := 2.0

var _picker: Container
var _id: String

func _init(picker: Container, id: String) -> void:
	_picker = picker
	_id = id
	mouse_filter = Control.MOUSE_FILTER_IGNORE
	set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	picker.selected_id_changed.connect(queue_redraw)

func _ready() -> void:
	var button: BaseButton = get_parent()
	for change in [button.mouse_entered, button.mouse_exited, button.button_down, button.button_up]:
		change.connect(queue_redraw)

func _draw() -> void:
	var button: BaseButton = get_parent()
	if button.is_hovered():
		draw_rect(Rect2(Vector2.ZERO, size), Color(UiStyle.text, 0.55 if button.is_pressed() else 0.3))
	if _picker.selected_id == _id:
		_draw_outline(0.0, UiStyle.accent)
		_draw_outline(OUTLINE_WIDTH, Color.BLACK)
	elif button.is_hovered():
		_draw_outline(0.0, UiStyle.text)

func _draw_outline(inset: float, color: Color) -> void:
	draw_rect(Rect2(Vector2.ZERO, size).grow(-inset - OUTLINE_WIDTH / 2.0), color, false, OUTLINE_WIDTH)

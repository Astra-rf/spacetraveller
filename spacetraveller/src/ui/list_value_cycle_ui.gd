extends Node
class_name ListValueCycleUI

## Reusable component for 1-column lists of settings. Left/Right steps through
## data-defined options or toggles a value; Enter and a click step forward.

@export var list_container: ButtonListContainer

## Turn off while the keyboard controls something else in the window.
var enabled := true

signal value_changed(id: String, new_value: Variant)

func _ready() -> void:
	InputManager.ui_directional_input.connect(_on_directional_input)
	InputManager.ui_accept.connect(_on_accept_input)
	if list_container:
		list_container.item_selected.connect(func(_index, _data): update_arrows())
		list_container.item_activated.connect(func(_index, data): _step_value(data, 1))

func _on_directional_input(direction: Vector2) -> void:
	if not _is_active() or not list_container: return
	
	# Always handle vertical navigation
	if direction.y != 0:
		list_container.handle_directional_input(Vector2(0, direction.y))
	
	# Only cycle on horizontal input if in 1-column mode
	if direction.x != 0 and list_container.columns == 1:
		_step_value(_get_selected_data(), int(direction.x))

func _on_accept_input() -> void:
	if not _is_active() or not list_container: return
	_step_value(_get_selected_data(), 1)

## Shows arrows around the selected value. Call again after filling the list.
func update_arrows() -> void:
	for i in range(list_container.get_button_count()):
		var data: Dictionary = list_container._get_data_for_button_index(i)
		var value = str(data.get("right", ""))
		var can_change: bool = data.has("options") or data.get("type") == "toggle"
		if i == list_container.selected_index and can_change:
			value = "< %s >" % value
		list_container.get_button(i).set_right_text(value)

func _get_selected_data() -> Variant:
	return list_container._get_data_for_button_index(list_container.selected_index)

func _step_value(data: Variant, delta: int) -> void:
	if not data is Dictionary: return
	if data.has("options"):
		_cycle_options(data, delta)
	elif data.get("type") == "toggle":
		_toggle_value(data)

func _cycle_options(data: Dictionary, delta: int) -> void:
	var options = data["options"]
	var current = data.get("current", 0)
	var next = (current + delta + options.size()) % options.size()
	
	value_changed.emit(data["id"], options[next])

func _toggle_value(data: Dictionary) -> void:
	var current = data.get("value", false)
	value_changed.emit(data["id"], !current)

func _is_active() -> bool:
	if not enabled: return false
	var parent = get_parent()
	if parent is CanvasItem:
		return parent.is_visible_in_tree()
	if parent is Window:
		return parent.visible
	return false

extends BaseWindow
class_name OptionsWindow

@export var list_container: ButtonListContainer
@export var reset_button: Button
@export var close_button: Button

var cycle_logic: ListValueCycleUI

# Tab moves the keyboard between the list and the buttons below it.
var _in_footer := false
var _footer_index := 0
var _list_index := 0

func _ready() -> void:
	super._ready()
	visible = false
	
	cycle_logic = ListValueCycleUI.new()
	cycle_logic.list_container = list_container
	add_child(cycle_logic)
	
	cycle_logic.value_changed.connect(_on_value_changed)
	if reset_button:
		reset_button.pressed.connect(_on_reset_pressed)
	
	list_container.item_selected.connect(_on_list_item_selected)
	InputManager.menu_toggled.connect(_on_menu_toggled)
	InputManager.ui_next_tab.connect(_on_tab_pressed)
	InputManager.ui_prev_tab.connect(_on_tab_pressed)
	InputManager.ui_directional_input.connect(_on_directional_input)
	InputManager.ui_accept.connect(_on_accept_input)
	
	refresh_list()

func _on_menu_toggled(id: String, is_open: bool, _params: Dictionary) -> void:
	if id == "options":
		if is_open:
			open()
		else:
			visible = false

func open() -> void:
	call_deferred("set_visible", true)
	_set_in_footer(false)
	refresh_list()

func _on_tab_pressed() -> void:
	if visible:
		_set_in_footer(not _in_footer)

func _on_directional_input(direction: Vector2) -> void:
	if not visible or not _in_footer or direction.x == 0:
		return
	_footer_index = 1 - _footer_index
	_update_footer()

func _on_accept_input() -> void:
	if visible and _in_footer:
		# Deferred, so the menu behind does not react to the same key press.
		_get_footer_buttons()[_footer_index].pressed.emit.call_deferred()

# The mouse can select a row while the keyboard is on the buttons.
func _on_list_item_selected(index: int, _data: Variant) -> void:
	if _in_footer:
		_list_index = index
		_set_in_footer(false)

func _set_in_footer(in_footer: bool) -> void:
	if in_footer == _in_footer:
		return
	_in_footer = in_footer
	cycle_logic.enabled = not in_footer
	if in_footer:
		_list_index = list_container.selected_index
		_footer_index = 0
	_update_list_selection()
	_update_footer()

func _update_list_selection() -> void:
	list_container.selected_index = -1 if _in_footer else _list_index
	list_container._update_selection_visuals()
	cycle_logic.update_arrows()

func _update_footer() -> void:
	var buttons := _get_footer_buttons()
	for i in range(buttons.size()):
		var is_selected := _in_footer and i == _footer_index
		buttons[i].theme_type_variation = &"ListButtonSelected" if is_selected else &""

func _get_footer_buttons() -> Array[Button]:
	return [reset_button, close_button]

func refresh_list() -> void:
	if not list_container: return
	
	var data = []
	for key in SettingsManager.registry:
		var def = SettingsManager.registry[key]
		if not def.has("ui"): continue
		
		var current_val = SettingsManager.get_val(key)
		var item = {
			"id": key,
			"left": def.ui.label,
		}
		
		if def.ui.type == "cycle":
			var options = def.ui.get_options.call()
			item["options"] = options
			item["current"] = current_val
			item["right"] = str(options[current_val])
		elif def.ui.type == "toggle":
			item["type"] = "toggle"
			item["value"] = current_val
			item["right"] = "On" if current_val else "Off"
		
		if def.ui.has("is_available") and not def.ui.is_available.call():
			_lock_item(item)
		
		data.append(item)
	
	list_container.set_data(data)
	if _in_footer:
		_update_list_selection()
	else:
		cycle_logic.update_arrows()

# Greys out a setting that has no effect right now. It can be selected but not changed.
func _lock_item(item: Dictionary) -> void:
	item.erase("options")
	item.erase("type")
	var color := UiStyle.muted.to_html(false)
	for side in ["left", "right"]:
		item[side] = "[color=#%s]%s[/color]" % [color, item[side]]

func _on_value_changed(id: String, new_value: Variant) -> void:
	var def = SettingsManager.registry.get(id)
	if not def: return
	
	var final_value = new_value
	
	if def.ui.type == "cycle":
		var options = def.ui.get_options.call()
		var idx = options.find(new_value)
		if idx != -1:
			final_value = idx
		else:
			return
	
	SettingsManager.update_and_apply(id, final_value)
	refresh_list()

func _on_reset_pressed() -> void:
	# Reset all registered settings to their defaults
	for key in SettingsManager.registry:
		var def = SettingsManager.registry[key]
		SettingsManager.update_and_apply(key, def.default, false)
	
	SettingsManager.save_settings()
	refresh_list()

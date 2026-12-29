extends Node

signal map_toggled
signal map_view_toggled
signal map_names_toggled
signal view_panned(relative: Vector2)
signal map_stepped(step: Vector2)
signal view_zoomed(zoom: int)
signal view_centered
signal play_zoomed(zoom: int)

signal debug_toggled(enabled: bool)
signal directional_input(direction: Vector2)
signal look_directional_input(direction: Vector2)
signal ui_directional_input(direction: Vector2)
signal ui_accept
signal ui_cancel
signal ui_delete
signal ui_next_tab
signal ui_prev_tab
signal ui_drop_requested(all: bool)
signal ui_wear_requested
signal ui_wield_requested
signal confirmation_directional_input(direction: Vector2)
signal confirmation_accept
signal confirmation_cancel
signal menu_close_requested(id: String)
signal activity_cancel_requested
signal sleep_requested

signal menu_toggled(id: String, is_open: bool, params: Dictionary)
signal structure_editor_toggled(active: bool)
signal look_mode_changed(active: bool)

signal input_captured(event: InputEvent)

signal action_smash_requested
signal action_pickup_requested
signal action_close_requested
signal action_examine_requested
signal action_ascend_requested
signal action_descend_requested
signal toggle_run_requested
signal exploration_right_click(pos: Vector2)

signal structure_mode_changed(mode :String)
signal structure_key_input(key :String)
signal structure_mouse_input(button: String, action: MouseAction)
enum MouseAction { PRESS, RELEASE, DRAG }

enum InputMode { EXPLORATION, LOOK, MAP, STRUCTURE, MENU, CONFIRMATION, ACTIVITY }
var current_mode: InputMode = InputMode.EXPLORATION
var _mode_stack: Array[InputMode] = []
var active_menu_id: String = ""
var is_shift_pressed = false
var is_ctrl_pressed = false
var is_capturing: bool = false
var debug_mode_enabled: bool = false

var default_mappings: Dictionary = {}

var contexts = {}
var active_context: InputContext

func _ready() -> void:
	# Snapshot default mappings before any custom overrides are loaded
	for group in InputSettings.BINDABLE_ACTIONS:
		for action in InputSettings.BINDABLE_ACTIONS[group]:
			var action_id = action.id
			if InputMap.has_action(action_id):
				default_mappings[action_id] = InputMap.action_get_events(action_id)

	contexts = {
		InputMode.EXPLORATION: InputContext.ExplorationContext.new(self),
		InputMode.LOOK: InputContext.LookContext.new(self),
		InputMode.MAP: InputContext.MapContext.new(self),
		InputMode.STRUCTURE: InputContext.StructureContext.new(self),
		InputMode.MENU: InputContext.MenuContext.new(self),
		InputMode.CONFIRMATION: InputContext.ConfirmationContext.new(self),
		InputMode.ACTIVITY: InputContext.ActivityContext.new(self)
	}
	active_context = contexts.get(current_mode)
	ui_cancel.connect(_on_ui_cancel)
	
	SettingsManager.load_settings()

func _on_ui_cancel():
	if current_mode == InputMode.MENU:
		menu_close_requested.emit(active_menu_id)

func push_mode(mode: InputMode, _params: Dictionary = {}):
	_mode_stack.append(current_mode)
	set_mode(mode, _params)

func start_capture():
	is_capturing = true

func stop_capture():
	is_capturing = false

func pop_mode():
	if _mode_stack.is_empty():
		return
	
	if current_mode == InputMode.MENU and active_menu_id != "":
		menu_toggled.emit(active_menu_id, false, {})
		active_menu_id = ""
		
	var prev_mode = _mode_stack.pop_back()
	set_mode(prev_mode)

# Stops held movement until the keys are pressed again.
func halt_movement() -> void:
	contexts[InputMode.EXPLORATION].move_processor.halt()

func reset_stack(initial_mode: InputMode = InputMode.EXPLORATION):
	_mode_stack.clear()
	set_mode(initial_mode)

func _unhandled_input(event: InputEvent):
	if is_capturing:
		if event.is_pressed() and (event is InputEventKey or event is InputEventJoypadButton):
			is_capturing = false
			input_captured.emit(event)
			get_viewport().set_input_as_handled()
		return

	# Global inputs
	if event.is_action_pressed("debug_mode"):
		debug_mode_enabled = not debug_mode_enabled
		if not debug_mode_enabled and active_menu_id == "debug":
			pop_mode()
		debug_toggled.emit(debug_mode_enabled)
		get_viewport().set_input_as_handled()
		return

	if event.is_action("shift"):
		is_shift_pressed = event.is_pressed()
	
	if event.is_action("ctrl"):
		is_ctrl_pressed = event.is_pressed()
	
	if active_context:
		if active_context.handle_input(event):
			get_viewport().set_input_as_handled()
			return
	
	# Transition inputs
	if event.is_action_pressed("open_inventory"):
		if current_mode == InputMode.EXPLORATION or current_mode == InputMode.MENU:
			open_menu_tab("inventory", "Inventory")
			get_viewport().set_input_as_handled()
			return

	if event.is_action_pressed("open_crafting"):
		if current_mode == InputMode.EXPLORATION or current_mode == InputMode.MENU:
			open_menu_tab("inventory", "Crafting")
			get_viewport().set_input_as_handled()
			return

	if event.is_action_pressed("open_health"):
		if current_mode == InputMode.EXPLORATION or current_mode == InputMode.MENU:
			open_menu_tab("inventory", "Health")
			get_viewport().set_input_as_handled()
			return

	if event.is_action_pressed("open_quests"):
		if current_mode == InputMode.EXPLORATION or current_mode == InputMode.MENU:
			toggle_menu("quests")
			get_viewport().set_input_as_handled()
			return

	if event.is_action_pressed("open_actions"):
		if current_mode == InputMode.EXPLORATION or current_mode == InputMode.MENU:
			toggle_menu("actions")
			get_viewport().set_input_as_handled()
			return

	if event.is_action_pressed("open_movement_modes"):
		if current_mode == InputMode.EXPLORATION or current_mode == InputMode.MENU:
			toggle_menu("movement_modes")
			get_viewport().set_input_as_handled()
			return

	if event.is_action_pressed("open_wait_menu"):
		if current_mode == InputMode.EXPLORATION or current_mode == InputMode.MENU:
			toggle_menu("wait")
			get_viewport().set_input_as_handled()
			return

	if event.is_action_pressed("open_sleep"):
		if current_mode == InputMode.EXPLORATION:
			sleep_requested.emit()
			get_viewport().set_input_as_handled()
			return

	if event.is_action_pressed("open_debug_menu"):
		if debug_mode_enabled and (current_mode == InputMode.EXPLORATION or current_mode == InputMode.MENU):
			toggle_menu("debug")
			get_viewport().set_input_as_handled()
			return

	if event.is_action_pressed("toggle_run"):
		if current_mode == InputMode.EXPLORATION:
			toggle_run_requested.emit()
			get_viewport().set_input_as_handled()
			return

	if event.is_action_pressed("open_nearby"):
		if current_mode == InputMode.EXPLORATION or current_mode == InputMode.MENU:
			toggle_menu("nearby")
			get_viewport().set_input_as_handled()
			return

	if event.is_action_pressed("open_map"):
		if current_mode == InputMode.MAP:
			pop_mode()
		elif current_mode == InputMode.EXPLORATION:
			push_mode(InputMode.MAP)
		get_viewport().set_input_as_handled()
		return

	if event.is_action_pressed("look_mode"):
		if current_mode == InputMode.EXPLORATION:
			push_mode(InputMode.LOOK)
			get_viewport().set_input_as_handled()
			return

	if event.is_action_pressed("open_structure_mode"):
		if current_mode == InputMode.STRUCTURE:
			pop_mode()
		elif current_mode == InputMode.EXPLORATION:
			push_mode(InputMode.STRUCTURE)
		get_viewport().set_input_as_handled()
		return

	if event.is_action_pressed("ui_cancel"):
		if current_mode == InputMode.EXPLORATION:
			var player: PlayerController = get_node_or_null("/root/Main/Player")
			if player == null or not player.cancel_targeting():
				toggle_menu("esc")
			get_viewport().set_input_as_handled()
			return

func _process(delta):
	if active_context:
		active_context.process(delta)

# Helper for UI or other components to set mode
func set_mode(mode: InputMode, _params: Dictionary = {}):
	if current_mode == mode and mode != InputMode.MENU: return
	
	var old_mode = current_mode
	var old_structure_active = _is_structure_mode_active(old_mode)
	if old_mode == InputMode.MENU and mode == InputMode.STRUCTURE:
		old_structure_active = true
	current_mode = mode
	active_context = contexts.get(current_mode)
	
	# Handle UI signals
	if old_mode == InputMode.MENU and current_mode != InputMode.MENU and current_mode != InputMode.CONFIRMATION:
		if active_menu_id != "":
			menu_toggled.emit(active_menu_id, false, {})
			active_menu_id = ""
	
	if old_mode == InputMode.MAP or current_mode == InputMode.MAP:
		map_toggled.emit()

	if old_mode == InputMode.LOOK or current_mode == InputMode.LOOK:
		look_mode_changed.emit(current_mode == InputMode.LOOK)
	
	var new_structure_active = _is_structure_mode_active(current_mode)
	if old_structure_active != new_structure_active:
		structure_editor_toggled.emit(new_structure_active)

func _is_structure_mode_active(mode: InputMode) -> bool:
	if mode == InputMode.STRUCTURE:
		return true
	return mode == InputMode.MENU and not _mode_stack.is_empty() and _mode_stack[-1] == InputMode.STRUCTURE

func open_menu_tab(id: String, tab: String) -> void:
	if current_mode == InputMode.MENU and active_menu_id == id:
		menu_toggled.emit(id, true, {"tab": tab})
	else:
		toggle_menu(id, {"tab": tab})

func toggle_menu(id: String, params: Dictionary = {}):
	if current_mode == InputMode.MENU and active_menu_id == id and params.is_empty():
		pop_mode()
	else:
		active_menu_id = id
		push_mode(InputMode.MENU, params)
		menu_toggled.emit(active_menu_id, true, params)

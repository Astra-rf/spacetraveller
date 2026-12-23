extends Node
class_name InputSettings

# Registry of bindable actions and their display names
# Organized by category/group

const BINDABLE_ACTIONS = {
	"Movement": [
		{"id": "up", "name": "Move Up"},
		{"id": "down", "name": "Move Down"},
		{"id": "left", "name": "Move Left"},
		{"id": "right", "name": "Move Right"}
	],
	"Actions": [
		{"id": "action_smash", "name": "Smash / Interact"},
		{"id": "action_close", "name": "Close"},
		{"id": "action_pickup", "name": "Pick Up"},
		{"id": "action_examine", "name": "Examine"},
		{"id": "ascend_level", "name": "Ascend Level"},
		{"id": "descent_level", "name": "Descend Level"},
		{"id": "open_inventory", "name": "Open Inventory"},
		{"id": "open_crafting", "name": "Crafting"},
		{"id": "open_health", "name": "Health"},
		{"id": "wield_item", "name": "Wield Item"},
		{"id": "open_quests", "name": "Open Quests"},
		{"id": "open_map", "name": "Open Map"},
		{"id": "look_mode", "name": "Look Around"},
		{"id": "zoom_in", "name": "Zoom In"},
		{"id": "zoom_out", "name": "Zoom Out"},
		{"id": "open_movement_modes", "name": "Movement Modes"},
		{"id": "toggle_run", "name": "Toggle Run"},
		{"id": "open_wait_menu", "name": "Wait"},
		{"id": "open_sleep", "name": "Sleep"},
		{"id": "stop_activity", "name": "Stop Activity"},
		{"id": "open_structure_mode", "name": "Structure Mode"}
	],
	"Structure Editor": [
		{"id": "structure_undo", "name": "Undo"},
		{"id": "structure_redo", "name": "Redo"},
		{"id": "structure_toggle_items", "name": "Toggle Items / Loot Tables"},
		{"id": "structure_toggle_npcs", "name": "Toggle NPCs / Entity Groups"},
		{"id": "delete", "name": "Delete Selected"}
	],
	"Map": [
		{"id": "center_player", "name": "Centre on You"},
		{"id": "map_world_view", "name": "World Map"},
		{"id": "map_names", "name": "Settlements and Roads"}
	],
	"Debug": [
		{"id": "debug_mode", "name": "Debug Mode"},
		{"id": "open_debug_menu", "name": "Debug Menu"}
	]
}

static func get_action_display_name(action_id: String) -> String:
	for group in BINDABLE_ACTIONS:
		for action in BINDABLE_ACTIONS[group]:
			if action.id == action_id:
				return action.name
	return action_id.capitalize()

static func get_bound_key_text(action_id: String) -> String:
	var events = InputMap.action_get_events(action_id)
	if events.is_empty():
		return "None"
	
	# Prefer keyboard keys for display in this menu
	for event in events:
		if event is InputEventKey:
			return event.as_text().replace(" (Physical)", "")
	
	# Fallback to first event
	return events[0].as_text().replace(" (Physical)", "")

static func get_full_list() -> Array:
	var list = []
	for group in BINDABLE_ACTIONS:
		list.append({"separator": group})
		for action in BINDABLE_ACTIONS[group]:
			list.append({
				"id": action.id,
				"display_name": action.name,
				"left": action.name,
				"right": get_bound_key_text(action.id)
			})
	return list

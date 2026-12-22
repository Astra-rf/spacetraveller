extends BaseListTab

func _get_display_data() -> Array:
	var data = []
	for action in Player.available_actions:
		data.append({
			"display_name": action.get_action_name(),
			"description": "Trigger " + action.get_action_name() + " action.",
			"action_ref": action
		})
	data.append({"display_name": "Wait", "description": "Let time pass.", "menu": "wait"})
	data.append({"display_name": "Sleep", "description": "Sleep until rested.", "sleep": true})
	return data

func _on_item_activated() -> void:
	if _items_cache.is_empty() or selected_index < 0:
		return

	var action_data = _items_cache[selected_index]
	if action_data.has("sleep"):
		InputManager.pop_mode()
		InputManager.sleep_requested.emit.call_deferred()
		return

	if action_data.has("menu"):
		InputManager.pop_mode()
		InputManager.toggle_menu.call_deferred(action_data["menu"])
		return

	Player._try_set_action(action_data["action_ref"])
	# Close the menu after selecting an action
	InputManager.pop_mode()

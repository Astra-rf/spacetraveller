extends BaseListTab

const TimeSteps := preload("res://src/time_steps.gd")

func _get_display_data() -> Array:
	var data: Array = []
	var status: Dictionary = Player.World.get_entity_condition_status(0)
	if float(status.get("current_stamina", 0.0)) < float(status.get("max_stamina", 0.0)):
		var seconds := ceili(float(status.get("stamina_recovery_time", 0.0)))
		data.append({"display_name": "Catch breath", "turns": maxi(seconds, 1)})
	data.append_array(TimeSteps.entries())
	return data

func _on_item_activated() -> void:
	if selected_index < 0 or selected_index >= _items_cache.size():
		return
	var seconds := float(_items_cache[selected_index].turns)
	Player.World.start_unless_threatened("Wait anyway?", Player.World.start_player_wait.bind(seconds))

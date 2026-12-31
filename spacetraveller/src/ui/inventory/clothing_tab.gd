extends ListDetailTab

@export var _GameWorld :GameWorld

func _get_display_data() -> Array:
	var equipped: Dictionary = _GameWorld.get_entity_clothing(0).get("equipped", {})
	var worn := {}
	for part_idx in equipped:
		for item_id in equipped[part_idx].values():
			worn[item_id] = true

	var formatted := []
	for item_id in worn:
		var part := str(ItemDb.get_clothing_slots(item_id)[0].get("part", ""))
		formatted.append({
			"id": item_id,
			"display_name": ItemDb.get_item_name(item_id),
			"description": ItemDb.get_item_description(item_id),
			"separator_key": part,
			"separator_label": {"torso": "Outfit", "head": "Hat"}.get(part, "Jewellery"),
		})
	return formatted

func _update_details_ui(item_data: Dictionary) -> void:
	_clear_detail_rows()
	_add_clothing_details(str(item_data["id"]))

func handle_action(action_name: String, _params: Dictionary = {}):
	if action_name == "wear":
		_unequip_selected_item()

func _unequip_selected_item():
	if _items_cache.is_empty() or selected_index < 0:
		return
	
	var item_id = _items_cache[selected_index]["id"]
	if _GameWorld.submit_player_remove_clothing(item_id):
		EventBus.post("inventory", "You take off %s." % _item_label(item_id), {"item_id": item_id})
		refresh_view()
	else:
		EventBus.post("inventory_warning", "You cannot take off %s." % _item_label(item_id), {"item_id": item_id})

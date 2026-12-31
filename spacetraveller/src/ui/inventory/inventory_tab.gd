extends ListDetailTab

@export var _GameWorld :GameWorld
@export var weightLabel: RichTextLabel

const EQUIPMENT_SLOT_ORDER = ["main_hand", "off_hand"]

func _post_inventory(message: String, metadata: Dictionary = {}) -> void:
	EventBus.post("inventory", message, metadata)

func _post_inventory_warning(message: String, metadata: Dictionary = {}) -> void:
	EventBus.post("inventory_warning", message, metadata)

func _get_display_data() -> Array:
	var formatted = []
	var equipment = _GameWorld.get_entity_equipment(0)
	for slot_name in EQUIPMENT_SLOT_ORDER:
		if not equipment.has(slot_name):
			continue
		var slot_data = equipment[slot_name]
		if not slot_data is Dictionary:
			continue
		var item_id = slot_data.get("item_id", "")
		if item_id == "":
			continue
		formatted.append({
			"id": item_id,
			"amount": 1,
			"display_name": ItemDb.get_item_name(item_id),
			"description": ItemDb.get_item_description(item_id),
			"quantity_text": "Wielded",
			"separator_key": "Wielded",
			"separator_label": "Wielded",
			"separator_sort": -1,
			"item_sort": EQUIPMENT_SLOT_ORDER.find(slot_name),
			"is_wielded": true,
			"slot_name": slot_name,
			"handling_ratio": float(slot_data.get("handling_ratio", 1.0)),
			"accuracy_modifier": float(slot_data.get("accuracy_modifier", 0.0)),
			"speed_multiplier": float(slot_data.get("speed_multiplier", 1.0)),
			"damage_multiplier": float(slot_data.get("damage_multiplier", 1.0))
		})

	var inv = _GameWorld.get_entity_inventory(0)
	var items = inv.get("items", {})
	
	var keys = items.keys()
	for item_id in keys:
		var amount = items[item_id]
		var category_id := str(ItemDb.get_item_category(item_id))
		formatted.append({
			"id": item_id,
			"amount": amount,
			"display_name": ItemDb.get_item_name(item_id),
			"description": ItemDb.get_item_description(item_id),
			"quantity_text": "x" + str(amount),
			"separator_key": category_id,
			"separator_label": str(ItemCategoryDb.get_display_name(category_id)),
			"separator_sort": int(ItemCategoryDb.get_sort_rank(category_id))
		})
	return formatted

func _update_details_ui(item_data: Dictionary) -> void:
	_clear_detail_rows()
	var item_id := str(item_data["id"])

	if item_data.get("is_wielded", false):
		_add_detail("State", "Wielded")
		_add_detail("Slot", str(item_data["slot_name"]).capitalize())
		_add_detail("Handling", "%d%%" % roundi(float(item_data.get("handling_ratio", 1.0)) * 100.0))
		_add_detail("Accuracy", "%+.0f points" % (float(item_data.get("accuracy_modifier", 0.0)) * 100.0))
		_add_detail("Speed", "×%.2f" % float(item_data.get("speed_multiplier", 1.0)))
		_add_detail("Damage handling", "×%.2f" % float(item_data.get("damage_multiplier", 1.0)))

	_add_medicine_details(item_data)

	_add_detail("Rarity", str(ItemDb.get_item_rarity(item_id)).capitalize())
	var tool_data: Dictionary = ItemDb.get_tool_data(item_id)
	if not tool_data.is_empty():
		var quality_names: PackedStringArray = []
		for quality in tool_data.get("qualities", []):
			quality_names.append(str(quality["name"]))
		_add_detail("Tool qualities", ", ".join(quality_names))

	var modifiers: Dictionary = ItemDb.get_item_modifiers(item_id)
	for key in modifiers:
		_add_detail(key.capitalize(), "%.1f" % modifiers[key])

	_add_clothing_details(item_id)

	var weapon_data = ItemDb.get_weapon_data(item_id)
	if not weapon_data.is_empty():
		_add_detail("Damage", str(weapon_data.get("damage", 0.0)))
		_add_detail("Profile", str(weapon_data.get("attack_profile", "")).replace("_", " ").capitalize())
		_add_detail("Manipulation", "%.1f" % float(weapon_data["manipulation_load"]))
		_add_detail("Reach", str(int(weapon_data.get("reach", 1))))

func _add_medicine_details(item_data: Dictionary) -> void:
	var tending: Dictionary = _GameWorld.get_player_tending_status(str(item_data["id"]))
	if tending.is_empty() or item_data.get("is_wielded", false):
		return
	_add_detail("Tend quality", "%d%%" % roundi(float(tending["quality"]) * 100.0))
	var parts: Array = tending["parts"]
	if parts.is_empty():
		_add_detail("Wounds", "None to tend")
		return
	_add_detail("Tends", str(parts[0]))
	_add_detail("Takes", TimeManager.format_short_duration(float(tending["seconds"])))

func _on_refresh() -> void:
	_update_totals()

func _update_totals() -> void:
	if weightLabel:
		var total_weight = _GameWorld.get_entity_inventory_weight(0)
		weightLabel.text = "Weight: [color=#66ff66]%.1f[/color]" % total_weight

func _on_item_activated() -> void:
	if _items_cache.is_empty() or selected_index < 0:
		return
	var item_data: Dictionary = _items_cache[selected_index]
	if item_data.get("is_wielded", false):
		return
	var item_id := str(item_data["id"])
	var tending: Dictionary = _GameWorld.get_player_tending_status(item_id)
	if tending.is_empty():
		return
	if tending["parts"].is_empty():
		_post_inventory_warning("You have no wounds to tend.")
	elif not bool(tending["can_use_hands"]):
		_post_inventory_warning("You cannot use your hands to tend your wounds.")
	else:
		_GameWorld.start_unless_threatened("Tend your wounds anyway?", _GameWorld.start_player_tending.bind(item_id))

func handle_action(action_name: String, params: Dictionary = {}):
	if action_name == "drop":
		_drop_selected_item(params.get("all", false))
	elif action_name == "wear":
		_wear_selected_item()
	elif action_name == "wield":
		_toggle_wield_selected_item()

func _wear_selected_item():
	if _items_cache.is_empty() or selected_index < 0:
		return
	
	var item_data = _items_cache[selected_index]
	if item_data.get("is_wielded", false):
		return
	var item_id = item_data["id"]
	if _GameWorld.submit_player_wear(item_id):
		_post_inventory("You wear %s." % _item_label(item_id), {"item_id": item_id})
		refresh_view()
	else:
		_post_inventory_warning("You cannot wear %s." % _item_label(item_id), {"item_id": item_id})

func _toggle_wield_selected_item():
	if _items_cache.is_empty() or selected_index < 0:
		return

	var item_data = _items_cache[selected_index]
	var item_id = item_data.get("id", "")
	if item_id == "":
		return

	if item_data.get("is_wielded", false):
		var slot_name = str(item_data.get("slot_name", ""))
		if slot_name == "":
			return
		if _GameWorld.submit_player_unwield(slot_name):
			_post_inventory("You stop wielding %s." % _item_label(item_id), {"item_id": item_id, "slot": slot_name})
			refresh_view()
		else:
			_post_inventory_warning("You cannot stop wielding %s." % _item_label(item_id), {"item_id": item_id, "slot": slot_name})
	else:
		if _GameWorld.submit_player_wield(item_id):
			_post_inventory("You wield %s." % _item_label(item_id), {"item_id": item_id})
			refresh_view()
		else:
			_post_inventory_warning("You cannot wield %s." % _item_label(item_id), {"item_id": item_id})

func _drop_selected_item(all: bool):
	if _items_cache.is_empty() or selected_index < 0:
		return
	
	var item_data = _items_cache[selected_index]
	if item_data.get("is_wielded", false):
		return
	var item_id = item_data["id"]
	var amount_to_remove = item_data["amount"] if all else 1
	
	if _GameWorld.submit_player_drop(item_id, amount_to_remove):
		_post_inventory("You drop %s." % _format_item_amount(item_id, amount_to_remove), {"item_id": item_id, "amount": amount_to_remove})
		refresh_view()

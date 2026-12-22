extends BaseListTab

const TimeSteps := preload("res://src/time_steps.gd")

const PAGE_MAIN := "main"
const PAGE_TIME := "time"
const PAGE_LIGHT := "light"
const PAGE_NEEDS := "needs"
const TIREDNESS_STAGES := [["Rested", 0.0], ["Tired", 191.0], ["Very tired", 383.0], ["Exhausted", 575.0]]

var _page := PAGE_MAIN

func _get_display_data() -> Array:
	match _page:
		PAGE_TIME:
			return TimeSteps.entries()
		PAGE_LIGHT:
			return [
				_sky_entry("Follow the sun", -1.0),
				_sky_entry("Always day", 1.0),
				_sky_entry("Always night", 0.0),
			]
		PAGE_NEEDS:
			return _tiredness_entries()
	return [
		{"display_name": "Time", "page": PAGE_TIME},
		{"display_name": "Light", "page": PAGE_LIGHT},
		{"display_name": "Needs", "page": PAGE_NEEDS},
	]

func _sky_entry(label: String, daylight: float) -> Dictionary:
	var current := " (on)" if TimeManager.daylight_override == daylight else ""
	return {"display_name": label + current, "daylight": daylight}

func _tiredness_entries() -> Array:
	var points := float(Player.World.get_entity_condition_status(0).get("tiredness", 0.0))
	var entries := []
	for i in TIREDNESS_STAGES.size():
		var stage: Array = TIREDNESS_STAGES[i]
		var next: float = TIREDNESS_STAGES[i + 1][1] if i + 1 < TIREDNESS_STAGES.size() else INF
		var current := " (on)" if points >= stage[1] and points < next else ""
		entries.append({"display_name": "Tiredness: %s%s" % [stage[0], current], "tiredness": stage[1]})
	return entries

func _open_page(page: String) -> void:
	_page = page
	selected_index = 0
	refresh_view()

func request_menu_close() -> bool:
	if _page == PAGE_MAIN:
		return false
	_open_page(PAGE_MAIN)
	return true

func on_menu_closed() -> void:
	_page = PAGE_MAIN
	selected_index = 0

func _on_item_activated() -> void:
	if selected_index < 0 or selected_index >= _items_cache.size():
		return
	var item: Dictionary = _items_cache[selected_index]
	if item.has("page"):
		_open_page(item.page)
		return
	if item.has("tiredness"):
		Player.World.set_entity_tiredness(0, float(item.tiredness))
		EventBus.post("debug", "[debug] %s." % str(item.display_name).trim_suffix(" (on)"))
		refresh_view()
		return
	if item.has("daylight"):
		TimeManager.daylight_override = float(item.daylight)
		Player.World.update_world_bubble(Player.World.get_player_position())
		EventBus.post("debug", "[debug] Sky light: %s." % str(item.display_name).trim_suffix(" (on)"))
		refresh_view()
		return
	TimeManager.advance_turn(int(item.turns))
	Player.World.update_world_bubble(Player.World.get_player_position())
	EventBus.post("debug", "[debug] Time set to %s, %s (%s)." % [
		TimeManager.get_time_string(),
		TimeManager.get_date_string(),
		TimeManager.get_sun_state(),
	])
	refresh_view()

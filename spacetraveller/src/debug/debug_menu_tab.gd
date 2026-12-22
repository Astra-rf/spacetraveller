extends BaseListTab

const TimeSteps := preload("res://src/time_steps.gd")

const PAGE_MAIN := "main"
const PAGE_TIME := "time"
const PAGE_LIGHT := "light"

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
	return [
		{"display_name": "Time", "page": PAGE_TIME},
		{"display_name": "Light", "page": PAGE_LIGHT},
	]

func _sky_entry(label: String, daylight: float) -> Dictionary:
	var current := " (on)" if TimeManager.daylight_override == daylight else ""
	return {"display_name": label + current, "daylight": daylight}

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

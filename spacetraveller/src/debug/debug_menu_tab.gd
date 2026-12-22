extends BaseListTab

const PAGE_MAIN := "main"
const PAGE_TIME := "time"

var _page := PAGE_MAIN

func _get_display_data() -> Array:
	match _page:
		PAGE_TIME:
			return _time_entries()
	return [{"display_name": "Time", "page": PAGE_TIME}]

func _time_entries() -> Array:
	var minute: int = TimeManager.TURNS_PER_MINUTE
	var hour: int = TimeManager.TURNS_PER_HOUR
	var day: int = TimeManager.TURNS_PER_DAY
	return [
		_entry("+10 minutes", 10 * minute),
		_entry("+1 hour", hour),
		_entry("+6 hours", 6 * hour),
		_entry("+1 day", day),
		_jump_entry("Next sunrise", TimeManager.turns_until_day_fraction(TimeManager.get_sunrise_fraction())),
		_jump_entry("Next noon", TimeManager.turns_until_day_fraction(0.5)),
		_jump_entry("Next sunset", TimeManager.turns_until_day_fraction(TimeManager.get_sunset_fraction())),
		_jump_entry("Next midnight", TimeManager.turns_until_day_fraction(0.0)),
		_entry("Next season", TimeManager.days_until_next_season() * day),
	]

func _entry(label: String, turns: int) -> Dictionary:
	return {"display_name": label, "turns": turns}

func _jump_entry(label: String, turns: int) -> Dictionary:
	var minutes := turns / TimeManager.TURNS_PER_MINUTE
	return _entry("%s (%dh %dm)" % [label, minutes / 60, minutes % 60], turns)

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
	TimeManager.advance_turn(int(item.turns))
	Player.World.update_world_bubble(Player.World.get_player_position())
	EventBus.post("debug", "[debug] Time set to %s, %s (%s)." % [
		TimeManager.get_time_string(),
		TimeManager.get_date_string(),
		TimeManager.get_sun_state(),
	])
	refresh_view()

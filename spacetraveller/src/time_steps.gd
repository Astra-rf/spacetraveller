static func entries() -> Array:
	var minute: int = TimeManager.TURNS_PER_MINUTE
	var hour: int = TimeManager.TURNS_PER_HOUR
	var day: int = TimeManager.TURNS_PER_DAY
	return [
		_entry("+10 minutes", 10 * minute),
		_entry("+1 hour", hour),
		_entry("+6 hours", 6 * hour),
		_entry("+1 day", day),
		_until_entry("Next sunrise", TimeManager.turns_until_day_fraction(TimeManager.get_sunrise_fraction())),
		_until_entry("Next noon", TimeManager.turns_until_day_fraction(0.5)),
		_until_entry("Next sunset", TimeManager.turns_until_day_fraction(TimeManager.get_sunset_fraction())),
		_until_entry("Next midnight", TimeManager.turns_until_day_fraction(0.0)),
		_entry("Next season", TimeManager.days_until_next_season() * day),
	]

static func _entry(label: String, turns: int) -> Dictionary:
	return {"display_name": label, "turns": turns}

static func _until_entry(label: String, turns: int) -> Dictionary:
	return _entry("%s (%s)" % [label, TimeManager.format_duration(turns)], turns)

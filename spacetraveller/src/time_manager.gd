extends Node

signal turn_passed
signal sky_light_changed(strength: int, sight_range: int)

enum Season { SPRING, SUMMER, AUTUMN, WINTER }

# Time Constants
const TURNS_PER_SECOND = 1
const SECONDS_PER_MINUTE = 60
const MINUTES_PER_HOUR = 60
const HOURS_PER_DAY = 24
const DAYS_PER_SEASON = 91

const TURNS_PER_MINUTE = TURNS_PER_SECOND * SECONDS_PER_MINUTE
const TURNS_PER_HOUR = TURNS_PER_MINUTE * MINUTES_PER_HOUR
const TURNS_PER_DAY = TURNS_PER_HOUR * HOURS_PER_DAY
const TURNS_PER_YEAR = TURNS_PER_DAY * DAYS_PER_SEASON * 4

# Seasonal Constants
const BASE_DAY_FRACTION = 0.5 # 12 hours
const DAY_VARIANCE = 0.166 # ±4 hours (4/24)
const BASE_INTENSITY = 0.8
const INTENSITY_VARIANCE = 0.2

const NIGHT_SKY_LIGHT = 1
const DAY_SKY_LIGHT = 15
const NIGHT_SIGHT_RANGE = 4
const DAY_SIGHT_RANGE = 60
const TWILIGHT_TURNS = TURNS_PER_HOUR

var total_turns: int = 28800: # Start at 08:00
	set(value):
		total_turns = value
		_update_environment()
var solar_input: float = 0.0
var sky_light: int = DAY_SKY_LIGHT
var sky_sight_range: int = DAY_SIGHT_RANGE
var daylight_override: float = -1.0:
	set(value):
		daylight_override = value
		_update_environment()
var _fractional_turns: float = 0.0

func advance_time(seconds: float) -> void:
	if seconds <= 0.0:
		return
	_fractional_turns += seconds
	var whole_turns := int(floor(_fractional_turns))
	if whole_turns <= 0:
		return
	_fractional_turns -= float(whole_turns)
	advance_turn(whole_turns)

func _ready() -> void:
	_update_environment()

func advance_turn(count: int = 1) -> void:
	var was_day := is_daytime()
	total_turns += count
	if is_daytime() != was_day:
		EventBus.post("time", "The sun rises." if is_daytime() else "The sun sets.")
	turn_passed.emit()

func reset() -> void:
	total_turns = 28800
	_fractional_turns = 0.0

func get_fractional_turns() -> float:
	return _fractional_turns

func set_fractional_turns(value: float) -> void:
	_fractional_turns = clampf(value, 0.0, 0.999999)

func is_daytime() -> bool:
	return bool(_get_environment_context().get("is_day", false))

func get_sunrise_fraction() -> float:
	return _get_environment_context().sunrise

func get_sunset_fraction() -> float:
	return _get_environment_context().sunset

func turns_until_day_fraction(fraction: float) -> int:
	var target := int(ceil(fraction * TURNS_PER_DAY)) % TURNS_PER_DAY
	var turns := posmod(target - total_turns % TURNS_PER_DAY, TURNS_PER_DAY)
	return turns if turns > 0 else TURNS_PER_DAY

func days_until_next_season() -> int:
	return DAYS_PER_SEASON - (total_turns / TURNS_PER_DAY) % DAYS_PER_SEASON

func _update_environment() -> void:
	var ctx = _get_environment_context()
	
	# 1. Update Solar Input
	if ctx.is_day:
		var sun_angle = (ctx.day_fraction - ctx.sunrise) / ctx.day_length * PI
		solar_input = sin(sun_angle) * ctx.max_intensity
	else:
		solar_input = 0.0

	var daylight: float = daylight_override if daylight_override >= 0.0 else _daylight_at(ctx)
	var strength := NIGHT_SKY_LIGHT + roundi((DAY_SKY_LIGHT - NIGHT_SKY_LIGHT) * daylight * daylight)
	var sight_range := roundi(NIGHT_SIGHT_RANGE * pow(float(DAY_SIGHT_RANGE) / NIGHT_SIGHT_RANGE, daylight))
	if strength != sky_light or sight_range != sky_sight_range:
		sky_light = strength
		sky_sight_range = sight_range
		sky_light_changed.emit(strength, sight_range)

func _daylight_at(ctx: Dictionary) -> float:
	var day_turn: float = ctx.day_fraction * TURNS_PER_DAY
	var from_horizon := minf(day_turn - ctx.sunrise * TURNS_PER_DAY, ctx.sunset * TURNS_PER_DAY - day_turn)
	return clampf(from_horizon / TWILIGHT_TURNS + 0.5, 0.0, 1.0)

# --- CORE ---

func _get_environment_context() -> Dictionary:
	var yearly_fraction = float(total_turns) / float(TURNS_PER_YEAR)
	var day_seconds = total_turns % TURNS_PER_DAY
	var day_fraction = float(day_seconds) / float(TURNS_PER_DAY)
	
	# seasonal_factor: 0 (Spring), 1 (Summer), 0 (Autumn), -1 (Winter)
	var seasonal_factor = sin(2.0 * PI * yearly_fraction)
	
	var day_length = BASE_DAY_FRACTION + (DAY_VARIANCE * seasonal_factor)
	var half_day = day_length / 2.0
	var sunrise = 0.5 - half_day
	var sunset = 0.5 + half_day
	
	return {
		"day_fraction": day_fraction,
		"seasonal_factor": seasonal_factor,
		"day_length": day_length,
		"sunrise": sunrise,
		"sunset": sunset,
		"is_day": day_fraction >= sunrise and day_fraction <= sunset,
		"max_intensity": BASE_INTENSITY + (INTENSITY_VARIANCE * seasonal_factor)
	}

func get_sun_state() -> String:
	var ctx = _get_environment_context()
	var f = ctx.day_fraction
	var hour = 1.0 / 24.0
	
	var states = [
		{"name": "Noon",    "active": abs(f - 0.5) < hour * 0.5},
		{"name": "Sunrise", "active": abs(f - ctx.sunrise) < hour},
		{"name": "Sunset",  "active": abs(f - ctx.sunset) < hour},
		{"name": "Day",     "active": ctx.is_day},
		{"name": "Night",   "active": true}
	]
	
	for state in states:
		if state.active:
			return state.name
			
	return "Unknown"

# --- UTILITIES ---

func get_time_string() -> String:
	return format_time(total_turns)

func get_date_string() -> String:
	return format_date(total_turns)

func format_time(turns: int) -> String:
	var total_seconds = turns / TURNS_PER_SECOND
	var hour = (total_seconds / (SECONDS_PER_MINUTE * MINUTES_PER_HOUR)) % HOURS_PER_DAY
	var minute = (total_seconds / SECONDS_PER_MINUTE) % MINUTES_PER_HOUR
	var second = total_seconds % SECONDS_PER_MINUTE
	return "%02d:%02d:%02d" % [hour, minute, second]

func format_duration(turns: int) -> String:
	var minutes := turns / TURNS_PER_MINUTE
	return "%dh %dm" % [minutes / MINUTES_PER_HOUR, minutes % MINUTES_PER_HOUR]

# Such as "2h 5m" or "1m 30s".
func format_short_duration(seconds: float) -> String:
	var total := maxi(0, ceili(seconds))
	var parts: PackedStringArray = []
	if total >= TURNS_PER_HOUR:
		parts.append("%dh" % (total / TURNS_PER_HOUR))
	if total % TURNS_PER_HOUR >= TURNS_PER_MINUTE:
		parts.append("%dm" % (total % TURNS_PER_HOUR / TURNS_PER_MINUTE))
	if total % TURNS_PER_MINUTE > 0 or parts.is_empty():
		parts.append("%ds" % (total % TURNS_PER_MINUTE))
	return " ".join(parts)

func format_date(turns: int) -> String:
	var total_days = turns / TURNS_PER_DAY
	var season_idx = (total_days / DAYS_PER_SEASON) % 4
	var day_in_season = (total_days % DAYS_PER_SEASON) + 1
	var season_name = Season.keys()[season_idx].capitalize()
	return "%d, %s" % [day_in_season, season_name]

func get_day_of_year() -> int:
	return (total_turns / TURNS_PER_DAY) + 1

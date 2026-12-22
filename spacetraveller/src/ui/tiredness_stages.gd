extends RefCounted

const STAGES := {
	"rested": {"label": "Rested", "message": "You feel rested."},
	"tired": {"label": "Tired", "message": "You feel tired."},
	"very_tired": {"label": "Very tired", "message": "You feel very tired."},
	"exhausted": {"label": "Exhausted", "message": "You are exhausted."},
}
const COLORS := {
	"tired": Color(0.85, 0.72, 0.36, 1.0),
	"very_tired": Color(0.90, 0.55, 0.28, 1.0),
	"exhausted": Color(0.89, 0.43, 0.43, 1.0),
}

static func label(stage: String) -> String:
	return STAGES.get(stage, {}).get("label", "--")

static func message(stage: String) -> String:
	return STAGES.get(stage, {}).get("message", "")

static func color(stage: String) -> Color:
	return COLORS.get(stage, UiStyle.text)

static func tooltip(status: Dictionary) -> String:
	return "Tiredness: %d points\nAccuracy: %+.0f points\nAction speed: %d%%\nCrafting time: %d%%" % [
		roundi(float(status.get("tiredness", 0.0))),
		float(status.get("tiredness_accuracy_modifier", 0.0)) * 100.0,
		roundi(float(status.get("tiredness_speed_multiplier", 1.0)) * 100.0),
		roundi(float(status.get("tiredness_craft_time_multiplier", 1.0)) * 100.0),
	]

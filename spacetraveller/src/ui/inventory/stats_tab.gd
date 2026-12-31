extends MarginContainer

@export var _GameWorld: GameWorld
@export var container: VBoxContainer

const CAPACITY_ORDER := ["moving", "manipulation", "perception", "speech"]
const COLOR_POSITIVE := Color(0.47, 0.78, 0.49, 1.0)
const COLOR_ATTENTION := Color(0.85, 0.72, 0.36, 1.0)
const COLOR_DANGER := Color(0.89, 0.43, 0.43, 1.0)
const PART_WIDTH := 250.0
const INJURIES_WIDTH_RATIO := 2.0
const BodyFigure := preload("res://src/ui/inventory/body_figure.gd")
const TirednessStages := preload("res://src/ui/tiredness_stages.gd")


func _ready() -> void:
	call_deferred("refresh_view")


func refresh_view() -> void:
	if not container or not _GameWorld:
		return

	for child in container.get_children():
		container.remove_child(child)
		child.queue_free()

	var status := _GameWorld.get_entity_condition_status(0)
	if status.is_empty():
		_add_empty_message("Condition information is unavailable.")
		return

	_build_summary(status)
	container.add_child(HSeparator.new())

	var columns := HBoxContainer.new()
	columns.size_flags_vertical = Control.SIZE_EXPAND_FILL
	columns.add_theme_constant_override("separation", 18)
	container.add_child(columns)

	_build_capacities(columns, status.get("capacities", {}))
	_build_body(columns, status)
	_build_injuries(columns, status)


func _build_summary(status: Dictionary) -> void:
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 8)

	_add_summary_value(row, "Body", float(status.get("body_integrity", 0.0)))
	_add_summary_gap(row)
	_add_summary_value(row, "Blood", float(status.get("blood", 0.0)))
	_add_summary_gap(row)
	_add_summary_value(row, "Stamina", float(status.get("stamina", 0.0)))
	container.add_child(row)

	var physiology_row := HBoxContainer.new()
	physiology_row.add_theme_constant_override("separation", 8)
	_add_summary_value(
		physiology_row,
		"Consciousness",
		float(status.get("consciousness", 0.0)))
	_add_summary_gap(physiology_row)
	_add_summary_value(
		physiology_row,
		"Pain",
		float(status.get("pain", 0.0)),
		true)
	if bool(status.get("downed", false)):
		_add_summary_gap(physiology_row)
		var downed := Label.new()
		downed.text = "DOWNED"
		downed.add_theme_color_override("font_color", COLOR_DANGER)
		physiology_row.add_child(downed)
	physiology_row.tooltip_text = "Consciousness ceiling: %d%%\nUntreated pain floor: %d%%\nPain accuracy: %+.0f points\nConsciousness accuracy: %+.0f points" % [
		roundi(float(status.get("consciousness_ceiling", 1.0)) * 100.0),
		roundi(float(status.get("pain_floor", 0.0)) * 100.0),
		float(status.get("pain_accuracy_modifier", 0.0)) * 100.0,
		float(status.get("consciousness_accuracy_modifier", 0.0)) * 100.0,
	]
	var stage := str(status.get("tiredness_stage", ""))
	if not stage.is_empty():
		_add_summary_gap(physiology_row)
		var tired_label := Label.new()
		tired_label.text = "Tiredness"
		physiology_row.add_child(tired_label)
		var tired_value := Label.new()
		tired_value.text = TirednessStages.label(stage)
		tired_value.add_theme_color_override("font_color", TirednessStages.color(stage))
		tired_value.mouse_filter = Control.MOUSE_FILTER_PASS
		tired_value.tooltip_text = TirednessStages.tooltip(status)
		physiology_row.add_child(tired_value)
	container.add_child(physiology_row)


func _add_summary_gap(row: HBoxContainer) -> void:
	var gap := Control.new()
	gap.custom_minimum_size.x = 18.0
	row.add_child(gap)


func _add_summary_value(row: HBoxContainer, label_text: String, value: float, lower_is_better := false) -> void:
	var label := Label.new()
	label.text = label_text
	row.add_child(label)
	var value_label := Label.new()
	value_label.text = "%d%%" % roundi(clampf(value, 0.0, 1.0) * 100.0)
	value_label.add_theme_color_override("font_color", _percentage_color(1.0 - value if lower_is_better else value))
	row.add_child(value_label)


func _build_capacities(parent: HBoxContainer, capacities: Dictionary) -> void:
	var panel := PanelContainer.new()
	panel.custom_minimum_size.x = 280.0
	panel.size_flags_vertical = Control.SIZE_EXPAND_FILL
	parent.add_child(panel)

	var margin := MarginContainer.new()
	_set_panel_margins(margin)
	panel.add_child(margin)

	var content := VBoxContainer.new()
	content.add_theme_constant_override("separation", 12)
	margin.add_child(content)
	content.add_child(_section_title("CAPACITIES"))

	for capacity_id in CAPACITY_ORDER:
		var capacity: Dictionary = capacities.get(capacity_id, {})
		if capacity.is_empty():
			continue
		content.add_child(_capacity_row(capacity))


func _capacity_row(capacity: Dictionary) -> Control:
	var row := HBoxContainer.new()
	var label := Label.new()
	label.text = str(capacity.get("label", capacity.get("id", "")))
	row.add_child(label)

	var spacer := Control.new()
	spacer.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	row.add_child(spacer)

	var value := clampf(float(capacity.get("value", 0.0)), 0.0, 1.0)
	var value_label := Label.new()
	value_label.text = "%d%%" % roundi(value * 100.0)
	if value <= 0.0:
		value_label.text += " - Incapable"
	value_label.add_theme_color_override("font_color", _percentage_color(value))
	row.add_child(value_label)

	var anatomical := float(capacity.get("anatomical", value))
	if not is_equal_approx(anatomical, value):
		row.tooltip_text = "Body: %d%%\nCurrent effective value: %d%%" % [
			roundi(anatomical * 100.0),
			roundi(value * 100.0),
		]
	return row


func _build_body(parent: HBoxContainer, status: Dictionary) -> void:
	var panel := PanelContainer.new()
	panel.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	parent.add_child(panel)
	var margin := MarginContainer.new()
	_set_panel_margins(margin)
	panel.add_child(margin)
	var figure := BodyFigure.new()
	margin.add_child(figure)
	figure.show_parts(status.get("parts", []))


func _build_injuries(parent: HBoxContainer, status: Dictionary) -> void:
	var panel := PanelContainer.new()
	panel.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	panel.size_flags_stretch_ratio = INJURIES_WIDTH_RATIO
	panel.size_flags_vertical = Control.SIZE_EXPAND_FILL
	parent.add_child(panel)

	var margin := MarginContainer.new()
	_set_panel_margins(margin)
	panel.add_child(margin)

	var scroll := ScrollContainer.new()
	scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	margin.add_child(scroll)

	var content := VBoxContainer.new()
	content.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	content.add_theme_constant_override("separation", 6)
	scroll.add_child(content)
	content.add_child(_section_title("INJURIES AND CONDITIONS"))

	var injured_parts := _injured_parts(status.get("parts", []))
	var body_effects: Array = status.get("body_effects", [])
	if injured_parts.is_empty() and body_effects.is_empty():
		var healthy := Label.new()
		healthy.text = "No injuries or conditions."
		healthy.theme_type_variation = &"MutedLabel"
		content.add_child(healthy)
		return

	for part in injured_parts:
		content.add_child(_injury_row(part))

	for effect_value in body_effects:
		if not effect_value is Dictionary:
			continue
		var effect_label := Label.new()
		effect_label.text = str(effect_value.get("type", "Condition")).capitalize()
		effect_label.add_theme_color_override("font_color", COLOR_DANGER)
		effect_label.mouse_filter = Control.MOUSE_FILTER_STOP
		effect_label.tooltip_text = _effect_text(effect_value)
		content.add_child(effect_label)

	var bleed_out_time := _GameWorld.get_bleed_out_time(0)
	if bleed_out_time >= 0.0:
		var warning := Label.new()
		warning.text = "Bleeding out in about %dm" % maxi(1, roundi(bleed_out_time / 60.0))
		warning.add_theme_color_override("font_color", COLOR_DANGER)
		content.add_child(warning)


# The worst first. What was on a lost limb is not listed on its own.
func _injured_parts(parts: Array) -> Array[Dictionary]:
	var injured: Array[Dictionary] = []
	var missing: Array[bool] = []
	for part in parts:
		var parent := int(part["parent_index"])
		var on_lost_limb: bool = parent >= 0 and missing[parent]
		missing.append(on_lost_limb or _is_missing(part))
		if not on_lost_limb and (float(part["integrity"]) < 0.999 or not part["effects"].is_empty()):
			injured.append(part)
	injured.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
		var bleeds := [_bleeding(a), _bleeding(b)]
		if not is_equal_approx(bleeds[0], bleeds[1]):
			return bleeds[0] > bleeds[1]
		if _is_missing(a) != _is_missing(b):
			return _is_missing(b)
		return float(a["integrity"]) < float(b["integrity"])
	)
	return injured


func _is_missing(part: Dictionary) -> bool:
	return float(part["integrity"]) <= 0.0


func _bleeding(part: Dictionary) -> float:
	var total := 0.0
	for effect in part["effects"]:
		if str(effect["type"]) == "bleed":
			total += float(effect["magnitude"])
	return total


# The part with its health on the left, and right next to it what is wrong with it.
func _injury_row(part: Dictionary) -> Control:
	var integrity := clampf(float(part["integrity"]), 0.0, 1.0)
	var color := _percentage_color(integrity)
	var panel := PanelContainer.new()
	panel.tooltip_text = _part_tooltip(part)
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 0)
	row.mouse_filter = Control.MOUSE_FILTER_PASS
	panel.add_child(row)

	var health := VBoxContainer.new()
	health.custom_minimum_size.x = PART_WIDTH
	health.add_theme_constant_override("separation", 0)
	health.mouse_filter = Control.MOUSE_FILTER_PASS
	row.add_child(health)
	var line_margin := _row_margin(4)
	line_margin.size_flags_vertical = Control.SIZE_EXPAND_FILL
	health.add_child(line_margin)
	var line := HBoxContainer.new()
	line.mouse_filter = Control.MOUSE_FILTER_PASS
	line_margin.add_child(line)
	var part_label := _colored_label(str(part["display_name"]), color)
	part_label.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	line.add_child(part_label)
	line.add_child(_colored_label("%d%%" % roundi(integrity * 100.0), color))
	var track := Control.new()
	track.custom_minimum_size.y = UiStyle.PIXEL
	track.mouse_filter = Control.MOUSE_FILTER_PASS
	health.add_child(track)
	var fill := ColorRect.new()
	fill.color = color
	fill.anchor_right = integrity
	fill.anchor_bottom = 1.0
	fill.mouse_filter = Control.MOUSE_FILTER_PASS
	track.add_child(fill)

	var margin := _row_margin(6)
	row.add_child(margin)
	var wounds := VBoxContainer.new()
	wounds.add_theme_constant_override("separation", 5)
	wounds.alignment = BoxContainer.ALIGNMENT_CENTER
	wounds.mouse_filter = Control.MOUSE_FILTER_PASS
	margin.add_child(wounds)
	for wound in _wound_lines(part):
		var wound_row := HBoxContainer.new()
		wound_row.add_theme_constant_override("separation", 10)
		wound_row.mouse_filter = Control.MOUSE_FILTER_PASS
		wounds.add_child(wound_row)
		var wound_label := Label.new()
		wound_label.text = wound["text"]
		wound_row.add_child(wound_label)
		if not wound["care"].is_empty():
			var care_label := Label.new()
			care_label.text = wound["care"]
			care_label.theme_type_variation = &"MutedLabel"
			wound_row.add_child(care_label)
	return panel


func _row_margin(bottom: int) -> MarginContainer:
	var margin := MarginContainer.new()
	margin.add_theme_constant_override("margin_left", 10)
	margin.add_theme_constant_override("margin_top", 6)
	margin.add_theme_constant_override("margin_right", 10)
	margin.add_theme_constant_override("margin_bottom", bottom)
	margin.mouse_filter = Control.MOUSE_FILTER_PASS
	return margin


# Wounds of the same kind and care are counted together, such as "Stab x2".
func _wound_lines(part: Dictionary) -> Array[Dictionary]:
	if _is_missing(part):
		return [{"text": "Missing", "care": ""}]
	var lines: Array[Dictionary] = []
	for wound in part["wounds"]:
		var kind := str(wound["kind"]).capitalize()
		var care := "Tended %d%%" % roundi(float(wound["tend_quality"]) * 100.0) if bool(wound["tended"]) else ""
		var known := lines.filter(func(line: Dictionary) -> bool: return line["kind"] == kind and line["care"] == care)
		if known.is_empty():
			lines.append({"kind": kind, "care": care, "count": 1})
		else:
			known[0]["count"] += 1
	for line in lines:
		line["text"] = line["kind"] if line["count"] == 1 else "%s x%d" % [line["kind"], line["count"]]
	return lines


func _colored_label(text: String, color: Color) -> Label:
	var label := Label.new()
	label.text = text
	label.add_theme_color_override("font_color", color)
	return label


func _part_tooltip(part: Dictionary) -> String:
	var integrity := clampf(float(part.get("integrity", 1.0)), 0.0, 1.0)
	var max_integrity := maxf(0.0, float(part.get("max_integrity", 0.0)))
	var current_integrity := integrity * max_integrity
	var lines: Array[String] = [
		"Hit points: %s/%s" % [
			_format_hit_points(current_integrity),
			_format_hit_points(max_integrity),
		]
	]
	for effect_value in part.get("effects", []):
		if effect_value is Dictionary:
			lines.append(_effect_text(effect_value))
	return "\n".join(lines)


func _format_hit_points(value: float) -> String:
	if is_equal_approx(value, roundf(value)):
		return str(roundi(value))
	return "%.1f" % value


func _effect_text(effect: Dictionary) -> String:
	var effect_type := str(effect.get("type", "condition"))
	var display_name := "Bleeding" if effect_type == "bleed" else effect_type.capitalize()
	var magnitude := clampf(float(effect.get("magnitude", 0.0)), 0.0, 1.0)
	return "%s  %d%%" % [display_name, roundi(magnitude * 100.0)]


func _section_title(text: String) -> Label:
	var label := Label.new()
	label.text = text
	label.theme_type_variation = &"HeadingLabel"
	return label


func _set_panel_margins(margin: MarginContainer) -> void:
	margin.add_theme_constant_override("margin_left", 14)
	margin.add_theme_constant_override("margin_top", 12)
	margin.add_theme_constant_override("margin_right", 14)
	margin.add_theme_constant_override("margin_bottom", 12)


func _percentage_color(value: float) -> Color:
	var normalized := clampf(value, 0.0, 1.0)
	if normalized >= 0.5:
		return COLOR_ATTENTION.lerp(COLOR_POSITIVE, (normalized - 0.5) * 2.0)
	return COLOR_DANGER.lerp(COLOR_ATTENTION, normalized * 2.0)


func _add_empty_message(text: String) -> void:
	var label := Label.new()
	label.text = text
	label.theme_type_variation = &"MutedLabel"
	container.add_child(label)

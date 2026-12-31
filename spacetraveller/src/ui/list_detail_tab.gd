class_name ListDetailTab extends BaseListTab

const SpacerLabelScene = preload("res://src/ui/spacer_label.tscn")

func _clear_detail_rows() -> void:
	for child in detailsContainer.get_children():
		child.queue_free()

func _add_detail(label: String, value: String) -> void:
	var inst = SpacerLabelScene.instantiate()
	detailsContainer.add_child(inst)
	inst.Label1.text = label
	inst.Label2.text = value

func _clear_details() -> void:
	titleLabel.text = ""
	descriptionLabel.text = ""
	_clear_detail_rows()

func _add_clothing_details(item_id: String) -> void:
	var slots: Array = ItemDb.get_clothing_slots(item_id)
	if slots.is_empty():
		return
	_add_detail("Parts", _format_clothing_slot_names(slots, "part"))
	_add_detail("Layers", _format_clothing_slot_names(slots, "layer"))
	_add_detail("Coverage", _format_clothing_slot_stat(slots, "coverage", true))
	_add_detail("Bash", _format_clothing_slot_stat(slots, "bash"))
	_add_detail("Cut", _format_clothing_slot_stat(slots, "cut"))
	_add_detail("Pierce", _format_clothing_slot_stat(slots, "pierce"))
	_add_detail("Bash through", _format_clothing_slot_stat(slots, "bash_transmission", true))

func _format_clothing_slot_names(slots: Array, key: String) -> String:
	var names: PackedStringArray = []
	for slot in slots:
		var slot_name := str(slot[key]).capitalize()
		if not names.has(slot_name):
			names.append(slot_name)
	return ", ".join(names)

func _format_clothing_slot_stat(slots: Array, key: String, as_percent := false) -> String:
	var values: PackedStringArray = []
	for slot in slots:
		var amount := float(slot[key])
		var display := "%d%%" % roundi(amount * 100.0) if as_percent else "%.1f" % amount
		values.append("%s %s" % [str(slot["part"]).capitalize(), display])
	return ", ".join(values)

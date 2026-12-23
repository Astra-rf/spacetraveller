extends PanelContainer

# The map's keys, shown beside it with whatever they are bound to.
const KEYS := [
	["center_player", "Centre on you"],
	["map_world_view", "World map"],
	["map_names", "Settlements and roads"],
]

@onready var rows: VBoxContainer = $Rows
var hover := Label.new()

func _ready() -> void:
	rows.add_child(hover)
	rows.add_child(HSeparator.new())
	visibility_changed.connect(_refresh)
	_refresh()

# The chunk under the mouse, or at the middle of the view after the keys moved it.
func set_hover(text: String) -> void:
	hover.text = text

func _refresh() -> void:
	if not is_visible_in_tree():
		return
	for child in rows.get_children():
		if child is HBoxContainer:
			child.queue_free()
	for key in KEYS:
		var line := HBoxContainer.new()
		var bound := Label.new()
		bound.theme_type_variation = "MutedLabel"
		bound.text = InputSettings.get_bound_key_text(key[0])
		bound.custom_minimum_size.x = 28
		line.add_child(bound)
		var name_label := Label.new()
		name_label.text = key[1]
		line.add_child(name_label)
		rows.add_child(line)

extends PanelContainer

## Lists what the groups under the mouse can turn into, and how often.

const MAX_LINES := 8
const MOUSE_GAP := Vector2(18, 18)

@onready var _text :RichTextLabel = $Text
var _groups := {}

func show_groups(groups: Dictionary) -> void:
	visible = !groups.is_empty()
	if !visible:
		return
	if groups != _groups:
		_groups = groups
		_text.clear()
		for type in groups:
			_add_group(type, groups[type])
		reset_size()
	position = get_viewport().get_mouse_position() + MOUSE_GAP

func _add_group(type: String, id: String) -> void:
	if _text.get_parsed_text():
		_text.newline()
	_text.push_color(GroupMarks.COLORS[type])
	_text.add_text(id)
	_text.pop()
	var chances := _chances(type, id)
	var members := chances.keys().filter(func(member): return chances[member] > 0.0005)
	members.sort_custom(func(a, b): return chances[a] > chances[b])
	for member in members.slice(0, MAX_LINES):
		_text.add_text("\n%d%% %s" % [maxi(1, roundi(chances[member] * 100)), member])
	if members.size() > MAX_LINES:
		_text.add_text("\n+%d more" % (members.size() - MAX_LINES))

func _chances(type: String, id: String) -> Dictionary:
	match type:
		"tile_group": return TileGroupDb.get_chances(id)
		"loot_table": return LootDb.get_chances(id)
		_: return EntityGroupDb.get_chances(id)

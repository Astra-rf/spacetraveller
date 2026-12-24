extends Node2D
class_name GroupMarks

## Marks the squares that hold a group with a coloured corner, and shows a creature group's first creature.

const COLORS := {
	"tile_group": Color("46d6c4"),
	"loot_table": Color("ffc440"),
	"entity_group": Color("ff6262")
}
const TAB_SIZE := 0.36

@onready var _editor := get_parent()
var shown := {}

func _draw() -> void:
	if !_editor.FastTilemap:
		return
	var tabs_on := {}
	shown = _editor.get_visible_group_rules()
	for type in shown:
		for rule in shown[type].values():
			var world_pos: Vector2i = _editor._world_pos_from_local(_editor._rule_pos_from_variant(rule.pos))
			var corner: Vector2 = (Vector2(world_pos) - _editor.playerOffset) * _editor.FastTilemap.get_cell_size()
			if type == "entity_group":
				_draw_creature(corner, str(rule.entity_group))
			_draw_tab(corner, COLORS[type], tabs_on.get(world_pos, 0))
			tabs_on[world_pos] = tabs_on.get(world_pos, 0) + 1

func _draw_creature(corner: Vector2, group: String) -> void:
	var region := FastTileMap.get_sprite_region(EntityGroupDb.get_atlas_coords(group))
	draw_texture_rect_region(_editor.FastTilemap.get_tilesheet(), Rect2(corner, Vector2.ONE * _editor.TILE_SIZE), region)

# Further groups on the same square put their tab to the left of the first.
func _draw_tab(corner: Vector2, color: Color, index: int) -> void:
	var tab: float = _editor.TILE_SIZE * TAB_SIZE
	var right: float = corner.x + _editor.TILE_SIZE - index * tab
	var left_point := Vector2(right - tab, corner.y)
	var low_point := Vector2(right, corner.y + tab)
	draw_colored_polygon(PackedVector2Array([left_point, Vector2(right, corner.y), low_point]), color)
	draw_line(left_point, low_point, Color.BLACK, 1.0)

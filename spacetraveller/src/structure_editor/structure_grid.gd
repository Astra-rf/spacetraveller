extends FlowContainer

signal selection_changed(id: String, is_primary: bool)
signal selected_id_changed

const COLUMNS := 8

var selected_id := "":
	set(value):
		selected_id = value
		selected_id_changed.emit()
var spacing = 1
var _db: Object
var _ids: Array = []
var _filter_query := ""

func _ready() -> void:
	resized.connect(_resize_buttons)

func start(_spacing :int, db: Object, filter_query: String = "", keep: Callable = Callable()) -> void:
	_db = db
	_filter_query = filter_query
	_ids = db.get_ids().filter(keep) if keep.is_valid() else db.get_ids()
	_rebuild()

func set_filter(filter_query: String) -> void:
	_filter_query = filter_query
	_rebuild()

func _rebuild() -> void:
	for child in get_children():
		child.queue_free()

	if !_db:
		return

	for raw_id in _ids:
		var id := str(raw_id)
		if _matches_filter(id):
			add_entry_button(id, _db)

func _button_size() -> Vector2:
	return Vector2.ONE * floorf(size.x / COLUMNS)

func _resize_buttons() -> void:
	for button in get_children():
		button.custom_minimum_size = _button_size()

func _matches_filter(id: String) -> bool:
	var query := _normalize_search(_filter_query)
	if query.is_empty():
		return true
	if _normalize_search(id).contains(query):
		return true

	for method_name in ["get_tile_name", "get_item_name"]:
		if _db.has_method(method_name):
			var display_name := str(_db.call(method_name, id))
			if _normalize_search(display_name).contains(query):
				return true
	return false

func _normalize_search(value: String) -> String:
	return value.to_lower().replace("_", " ").replace("-", " ").strip_edges()

func add_entry_button(id: String, db: Object) -> void:
	var button = preload("res://src/structure_editor/tile_button.tscn").instantiate()
	
	var atlas = db.get_atlas_coords(id)
	var new_atlas = button.texture_normal.duplicate()
	
	var has_creatures := db is RaceDb or db is EntityGroupDb
	new_atlas.atlas = Tilesets.entity_texture if has_creatures else Tilesets.texture
	new_atlas.region = FastTileMap.get_entity_region(atlas) if has_creatures else FastTileMap.get_sprite_region(atlas)
	
	button.texture_normal = new_atlas
	button.tooltip_text = id
	button.custom_minimum_size = _button_size()
	
	button.add_child(PickerMark.new(self, id))
	add_child(button)
	button.gui_input.connect(func(event):
		if event is InputEventMouseButton and event.pressed:
			if event.button_index == MOUSE_BUTTON_LEFT:
				selection_changed.emit(id, true)
			elif event.button_index == MOUSE_BUTTON_RIGHT:
				selection_changed.emit(id, false)
	)

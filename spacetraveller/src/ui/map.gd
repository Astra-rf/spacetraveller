extends Control

@onready var MapView :SubViewport = get_node("/root/Main/MapView")
@onready var Camera :ViewCamera = get_node("/root/Main/MapView/Camera")
@onready var MapRenderer :FastMapRenderer = get_node("/root/Main/MapView/MapRenderer")
@onready var playerChunk :Node2D = get_node("/root/Main/MapView/PlayerChunk")
@onready var Player :PlayerController = get_node("/root/Main/Player")
@onready var World :GameWorld = get_node("/root/Main/GameWorld")
@onready var ZLevelLabel :Label = get_node("ZLevelLabel")
@onready var Keys = get_node("../MapKeys")

const WorldMapLayer = preload("res://src/ui/world_map_layer.gd")
const MapSitesLayer = preload("res://src/ui/map_sites_layer.gd")
const MapRoadsLayer = preload("res://src/ui/map_roads_layer.gd")
const MapPicture = preload("res://src/ui/map_picture.gd")
const MapMarkers = preload("res://src/ui/map_markers.gd")

const CHUNK_ZOOMS: Array[float] = [0.125, 0.25, 0.375, 0.75, 1.0, 1.5, 2.0]
const WORLD_ZOOMS: Array[float] = [0.01, 0.02, 0.04, 0.08, 0.16]

var REGION_SIZE = GameWorld.get_region_size()
var TILE_SIZE = FastMapRenderer.get_tile_size()

var WorldLayer := WorldMapLayer.new()
var SitesLayer := MapSitesLayer.new()
var RoadsLayer := MapRoadsLayer.new()
var Picture := MapPicture.new()
var Markers := MapMarkers.new()
var _drawn_seed = null
var _world_view := false
var _zoom_ids := {false: CHUNK_ZOOMS.size() - 1, true: 2}
var _region_chunks := {}
var _follow_view := true
var _hover_chunk := Vector2i(1 << 30, 0)

func _ready():
	mouse_filter = Control.MOUSE_FILTER_PASS
	get_window().size_changed.connect(resize_viewport)
	resized.connect(resize_viewport)
	call_deferred("resize_viewport")
	MapView.canvas_item_default_texture_filter = Viewport.DEFAULT_CANVAS_ITEM_TEXTURE_FILTER_NEAREST

	visible = true
	Player.moved_chunk.connect(_on_player_moved_chunk)
	InputManager.view_zoomed.connect(_on_view_zoomed)
	InputManager.map_view_toggled.connect(_on_map_view_toggled)
	InputManager.map_names_toggled.connect(_on_map_names_toggled)
	InputManager.view_panned.connect(_on_view_panned)
	InputManager.map_stepped.connect(_on_map_stepped)
	InputManager.debug_toggled.connect(_on_debug_toggled)
	World.map_revealed.connect(_on_map_revealed)

	WorldLayer.visible = false
	MapView.add_child(WorldLayer)
	MapView.move_child(WorldLayer, 0)
	Picture.view = MapView
	Picture.z_index = 102
	Picture.z_as_relative = false
	MapView.add_child(Picture)
	Picture.add_layer(RoadsLayer)
	Picture.add_layer(SitesLayer)
	Markers.z_index = 103
	Markers.z_as_relative = false
	MapView.add_child(Markers)

	# Configure Camera
	Camera.centerNode = playerChunk
	Camera.viewport = MapView
	Camera.set_zoom_levels(CHUNK_ZOOMS, _zoom_ids[false])
	_sync_player_chunk_position()
	Camera._view_centered()

func _process(_delta: float) -> void:
	if is_visible_in_tree():
		Picture.follow(Camera.get_screen_center_position(), Vector2(MapView.size), Camera.zoom.x)
		_update_hover()
		var player: Variant = null
		if not _world_view:
			player = Vector2i(Player.chunkPos())
		if Markers.show_at(player, _hover_chunk, Camera.zoom.x):
			MapView.render_target_update_mode = SubViewport.UPDATE_ONCE

func _on_view_panned(_relative: Vector2) -> void:
	_follow_view = false

# Arrow keys move the chunk map by whole chunks at any zoom. A chunk is too small to step by on
# the world map, so there they move a fixed distance on screen.
func _on_map_stepped(step: Vector2) -> void:
	_follow_view = true
	if _world_view:
		Camera._view_panned(-step * FastTileMap.get_tile_size())
	else:
		Camera._update_camera_pos(((Camera.position / TILE_SIZE).floor() + step + Vector2(0.5, 0.5)) * TILE_SIZE)

func _update_hover() -> void:
	var chunk := _screen_pos_to_chunk(Vector2(MapView.size) * 0.5 if _follow_view else get_local_mouse_position())
	if chunk == _hover_chunk:
		return
	_hover_chunk = chunk
	Keys.set_hover("%d, %d\n%s" % [chunk.x, chunk.y, _chunk_name(chunk)])

func _chunk_name(chunk: Vector2i) -> String:
	var region := Vector2i(floori(chunk.x / float(REGION_SIZE)), floori(chunk.y / float(REGION_SIZE)))
	if not MapRenderer.has_region(region):
		return "Not generated yet"
	if not _region_chunks.has(region):
		_region_chunks[region] = World.get_region_chunks(region)
	if _fogged() and not World.is_chunk_known(chunk):
		return "Unknown"
	var local: Vector2i = chunk - region * REGION_SIZE
	return IdRegistry.get_string(_region_chunks[region][local.y * REGION_SIZE + local.x] & 0xFFFF).capitalize()

func _gui_input(event: InputEvent) -> void:
	if event is InputEventMouseMotion:
		_follow_view = false
	if event is InputEventMouseButton:
		if event.button_index == MOUSE_BUTTON_RIGHT and event.pressed and InputManager.debug_mode_enabled:
			var chunk_pos := _screen_pos_to_chunk(event.position)
			if _world_view:
				if not WorldLayer.bounds.has_point(Vector2(chunk_pos * TILE_SIZE)):
					return
			elif not MapRenderer.has_region(Vector2i(floori(chunk_pos.x / float(REGION_SIZE)), floori(chunk_pos.y / float(REGION_SIZE)))):
				return
			if Player.has_method("cancel_navigation"):
				Player.cancel_navigation()
			if World.teleport_player_to_chunk(chunk_pos):
				World.update_world_bubble(World.get_player_position())
				_refresh()
				accept_event()

func _screen_pos_to_chunk(screen_pos: Vector2) -> Vector2i:
	var viewport_size := Vector2(MapView.size)
	var offset := screen_pos - viewport_size * 0.5
	var map_pos := Camera.get_screen_center_position() + Vector2(
		offset.x / Camera.zoom.x,
		offset.y / Camera.zoom.y
	)
	return Vector2i(
		floori(map_pos.x / TILE_SIZE),
		floori(map_pos.y / TILE_SIZE)
	)

func _on_world_generated(_regionChunks: Dictionary) -> void:
	_refresh()
	MapView.size = get_size()
	_sync_player_chunk_position()

# Draws every region built so far; a new seed starts the map afresh.
func _refresh() -> void:
	if World.world_seed != _drawn_seed:
		_drawn_seed = World.world_seed
		_region_chunks.clear()
		MapRenderer.clear()
		var world_map: Dictionary = World.get_world_map()
		WorldLayer.load_world(world_map)
		SitesLayer.load_sites(world_map["sites"])
		RoadsLayer.load_roads(world_map["roads"], world_map["cell"])
		Camera.limits = WorldLayer.bounds
	var built: Array = World.get_built_regions()
	for region in built:
		if not MapRenderer.has_region(region):
			MapRenderer.set_region(region, World.get_region_chunks(region))
		MapRenderer.set_region_fog(region, World.get_known_chunks(region))
	_update_known_sites()
	WorldLayer.regions = built
	RoadsLayer.player_chunk = Vector2i(Player.chunkPos())
	_hover_chunk = Vector2i(1 << 30, 0)
	_update_view_mode()

func _on_view_zoomed(_z: int = 0) -> void:
	_update_world_layer.call_deferred()

# The chunk map and the world map each keep their own zoom.
func _on_map_view_toggled() -> void:
	_zoom_ids[_world_view] = Camera.zoomID
	_world_view = not _world_view
	Camera.set_zoom_levels(WORLD_ZOOMS if _world_view else CHUNK_ZOOMS, _zoom_ids[_world_view])
	if _world_view:
		Camera._update_camera_pos(Camera.position)
	else:
		Camera._view_centered()
	_update_view_mode()

func _on_map_names_toggled() -> void:
	SitesLayer.visible = not SitesLayer.visible
	RoadsLayer.show_roads = SitesLayer.visible
	Picture.invalidate()

# The chunk map shows only what the player has seen, unless in debug mode; the world map shows all.
func _fogged() -> bool:
	return not _world_view and not InputManager.debug_mode_enabled

func _on_debug_toggled(_enabled: bool) -> void:
	_hover_chunk = Vector2i(1 << 30, 0)
	_update_view_mode()

func _on_map_revealed(regions: Array) -> void:
	for region in regions:
		if MapRenderer.has_region(region):
			MapRenderer.set_region_fog(region, World.get_known_chunks(region))
	_update_known_sites()
	_hover_chunk = Vector2i(1 << 30, 0)
	Picture.invalidate()

func _update_known_sites() -> void:
	SitesLayer.known.clear()
	for site in World.get_known_sites():
		SitesLayer.known[site] = true

func _update_view_mode() -> void:
	MapRenderer.set_fog_visible(not InputManager.debug_mode_enabled)
	SitesLayer.fogged = _fogged()
	WorldLayer.visible = _world_view
	RoadsLayer.visible = _world_view
	MapRenderer.visible = not _world_view
	Picture.invalidate()
	_update_world_layer()

func _update_world_layer() -> void:
	WorldLayer.view_zoom = Camera.zoom.x
	WorldLayer.queue_redraw()
	MapView.render_target_update_mode = SubViewport.UPDATE_ONCE

func center_view() -> void:
	_refresh()
	_sync_player_chunk_position()
	_update_z_label()
	Camera._view_centered()

func _on_player_moved_chunk(chunkPos: Vector2) -> void:
	playerChunk.position = (chunkPos + Vector2(0.5, 0.5)) * TILE_SIZE

func _sync_player_chunk_position() -> void:
	_on_player_moved_chunk(Player.chunkPos())

func _update_z_label() -> void:
	if ZLevelLabel and World:
		ZLevelLabel.text = "Z: " + str(World.get_player_z())

func resize_viewport():
	MapView.size = _get_inner_size()
	Camera._update_camera_pos(Camera.position)

func _get_inner_size() -> Vector2:
	return Vector2(
		size.x,
		size.y)

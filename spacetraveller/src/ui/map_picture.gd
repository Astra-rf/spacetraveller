extends Sprite2D

# Roads and settlements are slow to draw, so they are drawn once into a picture somewhat larger than
# the view. Panning only moves the picture; a new one is made when its edge comes into view or the
# zoom changes.

const MARGIN := 300.0 # screen pixels around the view

var view: SubViewport

var _viewport := SubViewport.new()
var _zoom := 0.0
var _layers_changed := true
var _view_center := Vector2.ZERO
var _view_size := Vector2.ZERO
var _view_zoom := 1.0

func _ready() -> void:
	centered = false
	_viewport.transparent_bg = true
	_viewport.disable_3d = true
	_viewport.render_target_update_mode = SubViewport.UPDATE_DISABLED
	add_child(_viewport)
	texture = _viewport.get_texture()

func add_layer(layer: Node2D) -> void:
	_viewport.add_child(layer)

# Makes a new picture at the next follow(), for when what the layers show has changed.
func invalidate() -> void:
	_zoom = 0.0
	_layers_changed = true

# Keeps the picture under the view; called every frame with where the view is.
func follow(center: Vector2, view_size: Vector2, zoom: float) -> void:
	_view_center = center
	_view_size = view_size
	_view_zoom = zoom
	if zoom != _zoom or not _covers_view():
		_redraw()

func _covers_view() -> bool:
	var half := _view_size / 2.0 / _zoom
	return Rect2(position, Vector2(_viewport.size) / _zoom).encloses(Rect2(_view_center - half, half * 2.0))

func _redraw() -> void:
	_zoom = _view_zoom
	var size := Vector2i((_view_size + Vector2.ONE * MARGIN * 2.0).ceil())
	var corner := (_view_center * _zoom - Vector2(size) / 2.0).round()
	_viewport.size = size
	_viewport.canvas_transform = Transform2D(0.0, Vector2.ONE * _zoom, 0.0, -corner)
	for layer in _viewport.get_children():
		if _layers_changed or layer.view_zoom != _zoom:
			layer.view_zoom = _zoom
			layer.queue_redraw()
	_layers_changed = false
	position = corner / _zoom
	scale = Vector2.ONE / _zoom
	_viewport.render_target_update_mode = SubViewport.UPDATE_ONCE
	view.render_target_update_mode = SubViewport.UPDATE_ONCE

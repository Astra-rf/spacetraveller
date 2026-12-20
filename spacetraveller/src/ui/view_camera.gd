extends Camera2D
class_name ViewCamera

# Panning camera for the map, structure editor, etc.

@export var ZOOM_LVL : Array[float] = [0.75, 1.0, 1.5, 2.0]
@export var DRAG_SPEED : float = 1.0
@export var limits : Rect2 = Rect2(-1e8, -1e8, 2e8, 2e8)
@export var margins : MarginContainer
@export var viewport : SubViewport
@export var zoomID : int = 1
@export var locked :bool = false
var centerNode
var _home_position := Vector2.ZERO

func _ready() -> void:
	_home_position = position
	InputManager.view_panned.connect(_view_panned)
	InputManager.view_zoomed.connect(_view_zoomed)
	InputManager.view_centered.connect(_view_centered)
	Tilesets.changed.connect(_apply_zoom)
	
	_apply_zoom()

func set_zoom_levels(levels: Array[float], id: int) -> void:
	ZOOM_LVL = levels
	zoomID = clampi(id, 0, levels.size() - 1)
	_apply_zoom()

func _apply_zoom() -> void:
	zoom = Vector2.ONE * ZOOM_LVL[zoomID] * Tilesets.zoom_scale

func _view_panned(relative: Vector2):
	if locked: return
	_update_camera_pos(position - relative * DRAG_SPEED / zoom.x)

func _view_zoomed(z: int = 0):
	if locked: return
	
	var oldZoomID = zoomID
	zoomID = clamp(zoomID + z, 0, ZOOM_LVL.size() - 1)
	
	if oldZoomID != zoomID:
		_apply_zoom()
		_update_camera_pos(position)

func _view_centered():
	var target = centerNode.position if centerNode else _home_position
	_update_camera_pos(target)

func _update_camera_pos(newPos: Vector2):
	if locked: return
	
	if margins:
		var viewSize = margins.size
		if margins is MarginContainer:
			viewSize = Vector2(
				margins.size.x 
				- margins.get_theme_constant("margin_left") 
				- margins.get_theme_constant("margin_right"),
				margins.size.y 
				- margins.get_theme_constant("margin_top") 
				- margins.get_theme_constant("margin_bottom")
			)
			
		var halfSize = (viewSize / zoom.x) / 2.0
		
		var minPos = limits.position + halfSize
		var maxPos = limits.end - halfSize
		
		if maxPos.x < minPos.x:
			newPos.x = limits.position.x + limits.size.x / 2.0
		else:
			newPos.x = clamp(newPos.x, minPos.x, maxPos.x)
			
		if maxPos.y < minPos.y:
			newPos.y = limits.position.y + limits.size.y / 2.0
		else:
			newPos.y = clamp(newPos.y, minPos.y, maxPos.y)
	else:
		newPos.x = clamp(newPos.x, limits.position.x, limits.end.x)
		newPos.y = clamp(newPos.y, limits.position.y, limits.end.y)

	position = newPos
	
	if viewport:
		viewport.render_target_update_mode = SubViewport.UPDATE_ONCE

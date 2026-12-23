extends Window
class_name BaseWindow

enum SizePreset { LARGE, TALL, SMALL, COMPACT, FULL }

@export var size_preset: SizePreset = SizePreset.LARGE
var Player: Node2D:
	set(val):
		Player = val
		_propagate_player(self, val)

func _propagate_player(node: Node, p: Node2D):
	for child in node.get_children():
		if child is BaseListTab:
			child.Player = p
		_propagate_player(child, p)

func _ready() -> void:
	unfocusable = true
	# The frame drawn behind the window is also its background.
	transparent_bg = true
	initial_position = Window.WINDOW_INITIAL_POSITION_CENTER_MAIN_WINDOW_SCREEN
	get_tree().root.size_changed.connect(_update_window_size)
	# Some scenes connect the close button themselves.
	if not close_requested.is_connected(_on_close_requested):
		close_requested.connect(_on_close_requested)
	InputManager.menu_close_requested.connect(_on_cancel_pressed)
	
	_update_window_size()

func _update_window_size() -> void:
	var screen_size = get_tree().root.size
	var target_size = Vector2i.ZERO
	
	match size_preset:
		SizePreset.LARGE:
			target_size = Vector2i(screen_size.x * 0.8, screen_size.y * 0.8)
		SizePreset.TALL:
			target_size = Vector2i(screen_size.x * 0.4, screen_size.y * 0.8)
		SizePreset.SMALL:
			target_size = Vector2i(screen_size.x * 0.4, screen_size.y * 0.4)
		SizePreset.COMPACT:
			target_size = Vector2i(screen_size.x * 0.25, screen_size.y * 0.3)
		SizePreset.FULL:
			target_size = screen_size
			
	size = target_size
	
	# Center the window after resizing
	var pos = (screen_size - target_size) / 2
	position = pos

# Windows with a request_close method listen for their own menu id instead.
func _on_cancel_pressed(_menu_id: String) -> void:
	if visible and not has_method("request_close"):
		_on_close_requested()

func _on_close_requested() -> void:
	if has_method("request_close"):
		call("request_close")
	else:
		InputManager.pop_mode()

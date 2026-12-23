extends Node2D

# Corner brackets round the player's chunk (red) and the chunk the readout describes (white). They
# keep their size on screen at every zoom, and frame the whole chunk once it is bigger than that.

const EDGE := Color("#281f16")
const PLAYER := Color("#e03c31")
const HOVER := Color.WHITE
const MIN_SIDE := 16.0 # screen pixels
const PAD := 6.0
const WIDTH := 2.5
const ARM := 0.7 # of half the side

var tile_size: int = FastMapRenderer.get_tile_size()

var _zoom := 1.0
var _player = null
var _hover = null

# Redraws only when something moved; true when it did. A null chunk hides that marker.
func show_at(player, hover, zoom: float) -> bool:
	if player == _player and hover == _hover and zoom == _zoom:
		return false
	_player = player
	_hover = hover
	_zoom = zoom
	queue_redraw()
	return true

func _draw() -> void:
	if _hover != null:
		_brackets(_hover, HOVER)
	if _player != null:
		_brackets(_player, PLAYER)

func _brackets(chunk: Vector2i, color: Color) -> void:
	var pixel := 1.0 / _zoom
	var half := maxf(tile_size * _zoom + PAD, MIN_SIDE) / 2.0 * pixel
	var centre := (Vector2(chunk) + Vector2(0.5, 0.5)) * tile_size
	var corners: Array[PackedVector2Array] = []
	for sx in [-1.0, 1.0]:
		for sy in [-1.0, 1.0]:
			var corner := centre + Vector2(sx, sy) * half
			corners.append(PackedVector2Array([corner - Vector2(0.0, sy * half * ARM), corner, corner - Vector2(sx * half * ARM, 0.0)]))
	for line in corners:
		draw_polyline(line, EDGE, (WIDTH + 3.0) * pixel, true)
	for line in corners:
		draw_polyline(line, color, WIDTH * pixel, true)

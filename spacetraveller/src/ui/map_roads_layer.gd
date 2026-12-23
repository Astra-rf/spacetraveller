extends Node2D

# Roads and the player's dot on the world map, in the same units as the chunk map.

const ROAD_STYLES := {
	1: {"color": Color("#f0c896"), "width": 1.1},
	2: {"color": Color("#c98d4e"), "width": 1.7},
	3: {"color": Color("#f4efe2"), "width": 2.6},
}
const ROAD_EDGE := Color("#281f16")
const PLAYER_COLOR := Color("#e03c31")

var tile_size: int = FastMapRenderer.get_tile_size()
var view_zoom := 1.0
var player_chunk := Vector2i.ZERO
var show_roads := true

var _cell := 1
var _roads: Array = []
var _segments_by_zoom := {} # zoom: {road kind: every road of that kind as pairs of points}

func load_roads(roads: Array, cell: int) -> void:
	_cell = cell
	_roads = roads
	var to_map := Transform2D.IDENTITY.scaled(Vector2.ONE * tile_size)
	for road in _roads:
		road["points"] = to_map * PackedVector2Array(road["points"])
	_segments_by_zoom.clear()
	queue_redraw()

# The roads with only the points that move them by half a screen pixel or more at this zoom, each
# kind as one set of segments so it is drawn in one go.
func _segments(zoom: float) -> Dictionary:
	if _segments_by_zoom.has(zoom):
		return _segments_by_zoom[zoom]
	var tolerance := 0.5 / zoom
	var by_kind := {}
	for road in _roads:
		var kind: int = road["kind"] if ROAD_STYLES.has(road["kind"]) else 1
		var segments: PackedVector2Array = by_kind.get(kind, PackedVector2Array())
		var points := _simplify(road["points"], tolerance)
		for i in points.size() - 1:
			segments.append(points[i])
			segments.append(points[i + 1])
		by_kind[kind] = segments
	_segments_by_zoom[zoom] = by_kind
	return by_kind

# Douglas-Peucker: keeps the point farthest from the line between two kept points while it is
# more than tolerance away.
static func _simplify(points: PackedVector2Array, tolerance: float) -> PackedVector2Array:
	var n := points.size()
	if n < 3:
		return points
	var keep := PackedByteArray()
	keep.resize(n)
	keep[0] = 1
	keep[n - 1] = 1
	var spans: Array[Vector2i] = [Vector2i(0, n - 1)]
	while not spans.is_empty():
		var span: Vector2i = spans.pop_back()
		var farthest := -1
		var distance := tolerance
		for i in range(span.x + 1, span.y):
			var d := points[i].distance_to(Geometry2D.get_closest_point_to_segment(points[i], points[span.x], points[span.y]))
			if d > distance:
				distance = d
				farthest = i
		if farthest >= 0:
			keep[farthest] = 1
			spans.append(Vector2i(span.x, farthest))
			spans.append(Vector2i(farthest, span.y))
	var kept := PackedVector2Array()
	for i in n:
		if keep[i]:
			kept.append(points[i])
	return kept

func _draw() -> void:
	var pixel: float = 1.0 / view_zoom
	if show_roads:
		var road_scale: float = clampf(_cell * tile_size / pixel / 3.0, 0.7, 2.0)
		var segments := _segments(view_zoom)
		for edge in [true, false]:
			for kind in ROAD_STYLES:
				if not segments.has(kind):
					continue
				var style: Dictionary = ROAD_STYLES[kind]
				var width: float = (style["width"] * road_scale + (1.6 if edge else 0.0)) * pixel
				draw_multiline(segments[kind], ROAD_EDGE if edge else style["color"], width, true)

	draw_set_transform((Vector2(player_chunk) + Vector2(0.5, 0.5)) * tile_size, 0.0, Vector2.ONE * pixel)
	draw_circle(Vector2.ZERO, 6.0, ROAD_EDGE)
	draw_circle(Vector2.ZERO, 4.5, PLAYER_COLOR)
	draw_set_transform(Vector2.ZERO)

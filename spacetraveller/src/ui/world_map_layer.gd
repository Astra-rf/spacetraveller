extends Node2D

# The whole world at coarse resolution: terrain and the regions built so far. Drawn in the same units as the chunk map, so both line up.

const REGION_OUTLINE := Color("#c7d0ad")

var tile_size: int = FastMapRenderer.get_tile_size()
var region_size: int = GameWorld.get_region_size()
var bounds := Rect2()
var regions: Array = []
var view_zoom := 1.0

var _texture: ImageTexture

func _ready() -> void:
	texture_filter = CanvasItem.TEXTURE_FILTER_NEAREST

func load_world(world_map: Dictionary) -> void:
	var origin: Vector2i = world_map["origin"]
	var image: Image = world_map["image"]
	_texture = ImageTexture.create_from_image(image)
	bounds = Rect2(Vector2(origin * tile_size), Vector2(image.get_size() * int(world_map["cell"]) * tile_size))
	queue_redraw()

func _draw() -> void:
	if _texture == null:
		return
	var pixel: float = 1.0 / view_zoom
	draw_texture_rect(_texture, bounds, false)

	for region in regions:
		var rect := Rect2(Vector2(region * region_size * tile_size), Vector2.ONE * region_size * tile_size)
		draw_rect(rect, REGION_OUTLINE, false, pixel)


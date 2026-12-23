extends Node2D

# Settlements on the map: a dot each, and its name once zoomed in far enough. Drawn over both the
# chunk map and the world map; while fogged, only the ones the player knows of.

const OUTLINE := Color("#281f16")
const LABEL_OUTLINE := Color("#10181ccc")
# Dot radius in screen pixels, and the chunks per screen pixel below which the name shows.
const SITE_STYLES := {
	"city": {"color": Color("#ffffff"), "radius": 6.0, "label_below": INF},
	"town": {"color": Color("#ffcf5a"), "radius": 4.5, "label_below": 5.3},
	"village": {"color": Color("#f2a65a"), "radius": 2.8, "label_below": 2.7},
	"stronghold": {"color": Color("#ff2e93"), "radius": 4.0, "label_below": 3.6},
	"barbarian": {"color": Color("#b04fd1"), "radius": 4.5, "label_below": 3.6},
}
const SITE_ORDER := ["village", "barbarian", "stronghold", "town", "city"]

var tile_size: int = FastMapRenderer.get_tile_size()
var view_zoom := 1.0
var fogged := false
var known := {} # index in the world's site list: true

var _sites: Array = []
var _dots := {} # site type: its dot, one texture pixel per screen pixel

func _ready() -> void:
	for type in SITE_STYLES:
		_dots[type] = _make_dot(SITE_STYLES[type]["radius"], SITE_STYLES[type]["color"])

func _make_dot(radius: float, color: Color) -> ImageTexture:
	var outer := radius + 1.5
	var side := int(ceil(outer)) * 2 + 2
	var image := Image.create_empty(side, side, false, Image.FORMAT_RGBA8)
	for y in side:
		for x in side:
			var d := Vector2(x + 0.5, y + 0.5).distance_to(Vector2.ONE * side / 2.0)
			var pixel := OUTLINE.lerp(color, clampf(radius + 0.5 - d, 0.0, 1.0))
			pixel.a = clampf(outer + 0.5 - d, 0.0, 1.0)
			image.set_pixel(x, y, pixel)
	return ImageTexture.create_from_image(image)

func load_sites(sites: Array) -> void:
	_sites = []
	for i in sites.size():
		var site: Dictionary = sites[i].duplicate()
		site["index"] = i
		_sites.append(site)
	_sites.sort_custom(func(a, b): return SITE_ORDER.find(a["type"]) < SITE_ORDER.find(b["type"]))
	queue_redraw()

func _draw() -> void:
	var pixel: float = 1.0 / view_zoom
	var chunks_per_pixel: float = pixel / tile_size
	var font := ThemeDB.fallback_font
	for site in _sites:
		if fogged and not known.has(site["index"]):
			continue
		var style: Dictionary = SITE_STYLES[site["type"]]
		var at := (Vector2(site["position"]) + Vector2(0.5, 0.5)) * tile_size
		draw_set_transform(at, 0.0, Vector2.ONE * pixel)
		var dot: ImageTexture = _dots[site["type"]]
		draw_texture(dot, -dot.get_size() / 2.0)
		if chunks_per_pixel < style["label_below"]:
			var label_at := Vector2(style["radius"] + 4.0, 4.0)
			draw_string_outline(font, label_at, site["name"], HORIZONTAL_ALIGNMENT_LEFT, -1, 12, 3, LABEL_OUTLINE)
			draw_string(font, label_at, site["name"], HORIZONTAL_ALIGNMENT_LEFT, -1, 12, Color.WHITE)
	draw_set_transform(Vector2.ZERO)

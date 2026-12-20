extends Node

signal play_zoom_changed

const RESOLUTIONS = [
	Vector2i(800, 600),
	Vector2i(1024, 768),
	Vector2i(1280, 720),
	Vector2i(1366, 768),
	Vector2i(1600, 900),
	Vector2i(1920, 1080)
]

# The settings file stores the position in this list, so append new modes at the end.
# Godot's plain fullscreen is a borderless window that covers the screen.
const DISPLAY_MODES: Array[Dictionary] = [
	{"name": "Windowed", "mode": DisplayServer.WINDOW_MODE_WINDOWED},
	{"name": "Maximized", "mode": DisplayServer.WINDOW_MODE_MAXIMIZED},
	{"name": "Borderless", "mode": DisplayServer.WINDOW_MODE_FULLSCREEN},
	{"name": "Fullscreen", "mode": DisplayServer.WINDOW_MODE_EXCLUSIVE_FULLSCREEN},
]

# How large the game view is drawn, compared with its normal size. Whole numbers keep
# the pixels even. The settings file stores the position in this list.
const PLAY_ZOOMS: Array[float] = [0.5, 1.0, 2.0, 3.0]

var registry = {
	"display_mode": {
		"section": "Video",
		"default": 0,
		"apply": func(): _apply_video_settings(),
		"ui": {
			"label": "Display Mode",
			"type": "cycle",
			"get_options": func(): return DISPLAY_MODES.map(func(m): return m.name)
		}
	},
	"resolution_index": {
		"section": "Video",
		"default": 2,
		"apply": func(): _apply_video_settings(),
		"ui": {
			"label": "Resolution",
			"type": "cycle",
			"get_options": func(): return RESOLUTIONS.map(func(r): return str(r.x) + "x" + str(r.y)),
			"is_available": func(): return is_windowed()
		}
	},
	"play_zoom": {
		"section": "Video",
		"default": 1,
		"apply": func(): play_zoom_changed.emit(),
		"ui": {
			"label": "Zoom",
			"type": "cycle",
			"get_options": func(): return PLAY_ZOOMS.map(func(z): return str(int(z * 100)) + "%")
		}
	},
	"tileset": {
		"section": "Video",
		"default": 0,
		"apply": func(): _apply_tileset(),
		"ui": {
			"label": "Tileset",
			"type": "cycle",
			"get_options": func(): return Tilesets.get_names(),
			"is_available": func(): return Tilesets.list.size() > 1
		}
	},
	"ui_style": {
		"section": "Video",
		"default": 0,
		"apply": func(): UiStyle.apply(get_val("ui_style")),
		"ui": {
			"label": "Colour Style",
			"type": "cycle",
			"get_options": func(): return UiStyle.get_style_names()
		}
	}
}

var _config = ConfigFile.new()

func load_settings() -> void:
	var err = _config.load(App.settings_path)
	if err != OK:
		print("No settings file found or error loading, initializing with defaults.")
		_initialize_defaults_in_config()
	
	# Apply all registered settings on load
	var applied_funcs = []
	for key in registry:
		var def = registry[key]
		if not applied_funcs.has(def.apply):
			def.apply.call()
			applied_funcs.append(def.apply)
			
	_apply_keybinds()

func _initialize_defaults_in_config() -> void:
	for key in registry:
		var def = registry[key]
		if not _config.has_section_key(def.section, key):
			_config.set_value(def.section, key, def.default)
	save_settings()

func save_settings() -> void:
	var err = _config.save(App.settings_path)
	if err != OK:
		printerr("Failed to save settings to: ", App.settings_path)
	else:
		print("Settings saved to: ", App.settings_path)

func set_setting(section: String, key: String, value: Variant) -> void:
	_config.set_value(section, key, value)

func get_setting(section: String, key: String, default: Variant) -> Variant:
	return _config.get_value(section, key, default)

# Simplified accessors using the registry
func get_val(key: String) -> Variant:
	if not registry.has(key):
		printerr("Setting not found in registry: ", key)
		return null
	var def = registry[key]
	return get_setting(def.section, key, def.default)

func update_and_apply(key: String, value: Variant, auto_save: bool = true) -> void:
	if not registry.has(key):
		printerr("Setting not found in registry: ", key)
		return
	var def = registry[key]
	set_setting(def.section, key, value)
	def.apply.call()
	
	if auto_save:
		save_settings()

func _apply_tileset() -> void:
	# The chosen tileset may have been removed from the list since the last start.
	if get_val("tileset") >= Tilesets.list.size():
		set_setting("Video", "tileset", 0)
	Tilesets.apply(get_val("tileset"))

func is_windowed() -> bool:
	return DISPLAY_MODES[get_val("display_mode")].mode == DisplayServer.WINDOW_MODE_WINDOWED

func _apply_video_settings() -> void:
	var res_idx = get_val("resolution_index")
	var res = RESOLUTIONS[res_idx]
	
	DisplayServer.window_set_mode(DISPLAY_MODES[get_val("display_mode")].mode)
	if is_windowed():
		DisplayServer.window_set_size(res)
		var screen = DisplayServer.get_primary_screen()
		var screen_size = DisplayServer.screen_get_size(screen)
		var screen_pos = DisplayServer.screen_get_position(screen)
		DisplayServer.window_set_position(screen_pos + (screen_size - res) / 2)

func _apply_keybinds() -> void:
	if not _config.has_section("Controls"):
		return
		
	for action in _config.get_section_keys("Controls"):
		var events = _config.get_value("Controls", action)
		if events is Array:
			InputMap.action_erase_events(action)
			for event in events:
				if event is InputEvent:
					InputMap.action_add_event(action, event)

func save_keybind(action: String, events: Array, auto_save: bool = true) -> void:
	set_setting("Controls", action, events)
	if auto_save:
		save_settings()

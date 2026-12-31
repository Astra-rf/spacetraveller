extends GameWorld

const ACTIVITY_INFO_OWNER := "activity"
const ACTIVITY_VIEW_REFRESH_TURNS := 5 * 60
# Real time that a slow step takes for each game second, drawing included.
const STEP_SECOND_USEC := 20000
const STEP_MAX_SECONDS_PER_FRAME := 5
# Whoever moves is redrawn at once. Light and sight take longer to work out.
const STEP_VIEW_REFRESH_SECONDS := 10.0
const ACTIVITY_VERBS := {"wait": "waiting", "try_sleep": "trying to fall asleep", "crafting": "crafting", "tend": "tending your wounds"}

# Clockwise from east, as angles run on screen.
const DIRECTION_NAMES: Array[String] = ["east", "south-east", "south", "south-west", "west", "north-west", "north", "north-east"]

@export var Player :PlayerController
@export var ActivityConfirmation :ConfirmationPopup
@onready var BiomeNoise :FastNoiseLite = preload("res://noise/biome_noise.tres")

signal generated(regionChunks)

var seed_ :int = randi()
var _activity_view_turn := 0
var _activity_started_msec := 0
var _step_shown_usec := 0
var _step_view_seconds := 0.0
var _alerted := false
var _was_hurt := false
var _has_attacked := false

func _ready() -> void:
	setup_renderer()
	biome_noise = BiomeNoise
	_update_tilesheet()
	Tilesets.changed.connect(_update_tilesheet)
	world_seed = seed_

	InputManager.activity_cancel_requested.connect(_on_activity_cancel_requested)
	InputManager.sleep_requested.connect(_on_sleep_requested)
	player_action_resolved.connect(_on_player_action_resolved)
	player_hit_paused.connect(_on_player_hit_paused)
	player_step_started.connect(_on_player_step_started)
	player_step_advanced.connect(_on_player_step_advanced)
	entity_moved.connect(_on_entity_moved)
	combat_event.connect(_on_combat_event)
	InputManager.debug_toggled.connect(_on_debug_toggled)
	player_action_failed.connect(_on_player_action_failed)
	player_activity_started.connect(_on_player_activity_started)
	player_activity_checkpoint.connect(_on_player_activity_checkpoint)
	player_activity_interrupted.connect(_on_player_activity_interrupted)
	player_activity_completed.connect(_on_player_activity_completed)
	player_activity_cancelled.connect(_on_player_activity_cancelled)
	player_movement_mode_changed.connect(_on_player_movement_mode_changed)
	TimeManager.turn_passed.connect(_on_time_turn_passed)
	TimeManager.sky_light_changed.connect(set_sky_light)
	set_sky_light(TimeManager.sky_light, TimeManager.sky_sight_range)

func _update_tilesheet() -> void:
	refresh_entity_sprites()
	get_renderer().set_entity_sheet(Tilesets.entity_texture)
	get_renderer().tilesheet = Tilesets.texture

func _process(_delta: float) -> void:
	if is_player_step_running():
		_run_player_step()
		return
	if InputManager.current_mode == InputManager.InputMode.ACTIVITY and has_player_activity():
		var activity := get_player_activity()
		if str(activity.get("state", "")) == "running":
			process_player_activity_batch()

func _on_player_step_started() -> void:
	_step_shown_usec = Time.get_ticks_usec()
	_step_view_seconds = 0.0
	if InputManager.current_mode == InputManager.InputMode.EXPLORATION:
		InputManager.push_mode(InputManager.InputMode.ACTIVITY)
	update_world_bubble(get_player_position())
	_notice_threats()

# Passes the game seconds that are due by now.
func _run_player_step() -> void:
	var due := (Time.get_ticks_usec() - _step_shown_usec) / STEP_SECOND_USEC
	if due > STEP_MAX_SECONDS_PER_FRAME:
		_step_shown_usec += (due - STEP_MAX_SECONDS_PER_FRAME) * STEP_SECOND_USEC
		due = STEP_MAX_SECONDS_PER_FRAME
	for i in due:
		_step_shown_usec += STEP_SECOND_USEC
		advance_player_step(1.0)
		if not is_player_step_running():
			return

# The pause on a hit comes on top of the time a step takes.
func _on_player_hit_paused(usec: int) -> void:
	_step_shown_usec += usec

func _on_player_step_advanced(seconds: float) -> void:
	TimeManager.advance_time(seconds)
	_step_view_seconds += seconds
	if _step_view_seconds >= STEP_VIEW_REFRESH_SECONDS:
		_step_view_seconds = 0.0
		update_world_bubble(get_player_position())
	_notice_threats()

func _on_entity_moved(_entity_id: int, new_pos: Vector2i, _new_chunk: Vector2i) -> void:
	if is_player_step_running():
		get_renderer().update_area(Rect2i(new_pos, Vector2i.ONE))

func _on_player_action_resolved(_entity_id: int, cost: float, _next_turn_time: float) -> void:
	TimeManager.advance_time(cost)
	update_world_bubble(get_player_position())
	if InputManager.current_mode == InputManager.InputMode.ACTIVITY and not has_player_activity():
		InputManager.pop_mode()
	_notice_threats()
	# A hit in a fight the player is taking part in is no surprise.
	if _was_hurt and not _has_attacked and not InputManager.debug_mode_enabled:
		_alerted = _alerted or not _is_rushing() or get_visible_threat().is_empty()
	_stop_if_alerted()

func _on_combat_event(attacker_id: int, defender_id: int, damage: float, _result: String, _verb: String, _part: String) -> void:
	_has_attacked = _has_attacked or attacker_id == 0
	_was_hurt = _was_hurt or (defender_id == 0 and damage > 0.0)

# Threats in view when debugging ends are no news. The view is updated first.
func _on_debug_toggled(enabled: bool) -> void:
	if not enabled:
		notice_new_threats.call_deferred()

func _notice_threats() -> void:
	var threat := notice_new_threats()
	if threat.is_empty():
		return
	EventBus.post("threat", _threat_text(threat, true), threat)
	_alerted = _alerted or bool(threat["first"]) or not _is_rushing()

# Moving with shift stops for the first threat in view, but not for more of them.
func _is_rushing() -> bool:
	return InputManager.is_shift_pressed and Player.current_path.is_empty()

func _stop_if_alerted() -> void:
	if _alerted:
		InputManager.halt_movement()
		Player.stop_path()
	_alerted = false
	_was_hurt = false
	_has_attacked = false

func _on_player_action_failed(failure_id: String) -> void:
	if failure_id == "no_locomotion":
		EventBus.post("movement", "Your legs cannot support you.")
	elif failure_id == "downed":
		EventBus.post("movement", "You are too badly dazed to do that.")

func _on_player_movement_mode_changed(mode_id: String, reason: String) -> void:
	if reason == "downed":
		return
	var message := ""
	if reason == "exhausted":
		message = "You are too exhausted to keep running."
	elif mode_id == "run":
		message = "You start running."
	elif mode_id == "prone":
		message = "You lie down."
	else:
		message = "You start walking."
	EventBus.post("movement", message, {"mode": mode_id, "reason": reason})

func _on_player_activity_started(activity: Dictionary) -> void:
	_activity_view_turn = TimeManager.total_turns
	_activity_started_msec = Time.get_ticks_msec()
	_enter_activity_mode()
	InformationPanel.show_info(_activity_information_text(activity), ACTIVITY_INFO_OWNER)
	if bool(activity.get("restored", false)):
		return
	match str(activity.get("type", "")):
		"crafting":
			var recipe_name := String(RecipeDb.get_recipe_name(str(activity.get("subject_id", ""))))
			EventBus.post("inventory", "You begin crafting %s." % recipe_name, activity)
		"wait":
			EventBus.post("wait", "You start waiting.", activity)
		"try_sleep", "sleep":
			if activity.has("surface"):
				_post_lying_down(activity)
			if _is_asleep(activity):
				EventBus.post("sleep", "You fall asleep.", activity)

func _on_player_activity_checkpoint(activity: Dictionary) -> void:
	TimeManager.advance_time(float(activity.get("elapsed", 0.0)))
	if TimeManager.total_turns - _activity_view_turn >= ACTIVITY_VIEW_REFRESH_TURNS:
		_refresh_activity_view()

func _on_player_activity_interrupted(activity: Dictionary) -> void:
	_refresh_after_activity_time(activity)
	var interruption_id := str(activity.get("pending_interruption", ""))
	if interruption_id == "trouble_sleeping":
		_show_trouble_sleeping(activity)
	elif interruption_id == "manual_cancel":
		_show_cancel_interruption(activity)
	elif interruption_id == "hostile_spotted":
		_show_threat_interruption(activity)
	elif _is_sleep(activity):
		resolve_player_activity_interruption("stop")
	elif interruption_id == "attacked":
		_show_attack_interruption(activity)
	else:
		_show_generic_interruption(activity)

func _on_player_activity_completed(activity: Dictionary) -> void:
	InformationPanel.hide_info(ACTIVITY_INFO_OWNER)
	_refresh_after_activity_time(activity)
	if _is_wait(activity):
		EventBus.post("wait", "You finish waiting.", activity)
	elif _is_asleep(activity):
		EventBus.post("sleep", "You wake up rested." if bool(activity.get("rested", false)) else "You wake up.", activity)
	elif _is_tending(activity):
		_post_wounds_left(activity)
	else:
		_post_crafting_results(activity)
	if InputManager.debug_mode_enabled:
		EventBus.post("debug", "[debug] %s of game time took %.1f s." % [
			TimeManager.format_duration(int(activity.get("total_time", 0.0))),
			(Time.get_ticks_msec() - _activity_started_msec) / 1000.0,
		])
	_finish_activity_ui(activity)

func _post_wounds_left(activity: Dictionary) -> void:
	var item_id := str(activity.get("subject_id", ""))
	var tending := get_player_tending_status(item_id)
	if not tending.get("parts", []).is_empty() and int(tending["amount"]) == 0:
		EventBus.post("inventory_warning", "You have no %s left for your other wounds." % ItemDb.get_item_name(item_id), activity)

func _post_crafting_results(activity: Dictionary) -> void:
	var recipe_id := str(activity.get("subject_id", ""))
	var labels: Array[String] = []
	for result in activity.get("results", []):
		var item_id := str(result.get("item_id", ""))
		var amount := int(result.get("amount", 0))
		var item_name := String(ItemDb.get_item_name(item_id))
		var label := item_name if not item_name.is_empty() else item_id
		labels.append(label if amount <= 1 else "%s x%d" % [label, amount])
	EventBus.post("inventory", "You craft %s." % ", ".join(labels), {"recipe_id": recipe_id})

func _on_player_activity_cancelled(activity: Dictionary) -> void:
	InformationPanel.hide_info(ACTIVITY_INFO_OWNER)
	_refresh_after_activity_time(activity)
	var reason := str(activity.get("reason", ""))
	if _is_wait(activity):
		if reason != "death":
			EventBus.post("wait", "You stop waiting.", activity)
	elif _is_sleep(activity):
		if reason == "death":
			pass
		elif not _is_asleep(activity):
			EventBus.post("sleep", "You get up.", activity)
		elif reason == "attacked":
			EventBus.post("sleep", "You are woken by an attack!", activity)
		else:
			EventBus.post("sleep", "You wake up.", activity)
	elif _is_tending(activity):
		if reason != "death":
			EventBus.post("inventory", "You stop tending your wounds.", activity)
	elif reason == "requirements_missing":
		EventBus.post("inventory_warning", "Crafting stopped because required components or tools are no longer available.", activity)
	elif reason == "environment_changed":
		EventBus.post("inventory_warning", "Crafting stopped because the selected station changed or disappeared.", activity)
	elif reason != "death":
		EventBus.post("inventory", "You stop crafting.", activity)
	_finish_activity_ui(activity)

func _refresh_after_activity_time(activity: Dictionary) -> void:
	TimeManager.advance_time(float(activity.get("elapsed", 0.0)))
	_refresh_activity_view()

func _refresh_activity_view() -> void:
	_activity_view_turn = TimeManager.total_turns
	update_world_bubble(get_player_position())

func _enter_activity_mode() -> void:
	if InputManager.current_mode == InputManager.InputMode.MENU:
		InputManager.pop_mode()
	if InputManager.current_mode != InputManager.InputMode.ACTIVITY:
		InputManager.push_mode(InputManager.InputMode.ACTIVITY)

func _activity_information_text(activity: Dictionary) -> String:
	var activity_type := str(activity.get("type", ""))
	if activity_type == "wait":
		return "Waiting…"
	if activity_type == "sleep":
		return "Sleeping…"
	if activity_type == "try_sleep":
		return "Trying to sleep…"
	if activity_type == "tend":
		var part: Dictionary = get_entity_condition_status(0)["parts"][int(activity["target_part"])]
		return "Tending your %s…" % str(part["display_name"]).to_lower()
	if activity_type == "crafting":
		var recipe_name := String(RecipeDb.get_recipe_name(str(activity.get("subject_id", ""))))
		if not recipe_name.is_empty():
			return "Crafting %s…" % recipe_name

	var activity_name := activity_type.replace("_", " ").strip_edges().capitalize()
	if activity_name.is_empty():
		activity_name = "Working"
	return "%s…" % activity_name

func _finish_activity_ui(activity: Dictionary) -> void:
	if InputManager.current_mode == InputManager.InputMode.ACTIVITY:
		InputManager.pop_mode()
	_notice_threats()
	_stop_if_alerted()
	var return_menu := str(activity.get("return_menu", ""))
	if bool(activity.get("restore_menu", true)) and not return_menu.is_empty():
		var params := {"tab": str(activity.get("return_tab", "crafting"))}
		if bool(activity.get("has_crafting_station", false)) and str(activity.get("reason", "")) != "environment_changed":
			var station_position: Vector3i = activity["crafting_station_position"]
			params["station_pos"] = Vector2i(station_position.x, station_position.y)
			params["station_id"] = str(activity["crafting_station_tile_id"])
		InputManager.toggle_menu(return_menu, params)

func _is_wait(activity: Dictionary) -> bool:
	return str(activity.get("type", "")) == "wait"

func _is_tending(activity: Dictionary) -> bool:
	return str(activity.get("type", "")) == "tend"

func _is_sleep(activity: Dictionary) -> bool:
	return str(activity.get("type", "")) in ["try_sleep", "sleep"]

func _is_asleep(activity: Dictionary) -> bool:
	return str(activity.get("type", "")) == "sleep"

func _post_lying_down(activity: Dictionary) -> void:
	if bool(activity.get("comfortable", false)):
		EventBus.post("sleep", "This is a comfortable place to sleep.", activity)
	else:
		EventBus.post("sleep", "It's a little hard to get to sleep on this %s." % str(activity.get("surface", "ground")).to_lower(), activity)
	if bool(activity.get("too_bright", false)):
		EventBus.post("sleep", "It's too bright to sleep easily.", activity)
	EventBus.post("sleep", "You lie down preparing to fall asleep.", activity)

func _on_sleep_requested() -> void:
	if not _ask_if_threatened("Go to sleep anyway?", start_player_sleep):
		_confirm_start("Are you sure you want to go to sleep?", start_player_sleep)

# Starts something that takes a while, but asks first if a threat is in view.
func start_unless_threatened(question: String, start: Callable) -> void:
	if not _ask_if_threatened(question, start):
		start.call()

func _ask_if_threatened(question: String, start: Callable) -> bool:
	if InputManager.debug_mode_enabled:
		return false
	var threat := get_visible_threat()
	if threat.is_empty():
		return false
	EventBus.post("threat", _threat_text(threat, true), threat)
	_confirm_start("%s %s" % [_threat_text(threat), question], start)
	return true

func _confirm_start(question: String, start: Callable) -> void:
	ActivityConfirmation.show_confirm(question, [
		{"label": "No"},
		{"label": "Yes", "callback": start},
	])

func _on_activity_cancel_requested() -> void:
	if is_player_step_running():
		Player.cancel_navigation()
		return
	if has_player_activity() and not _is_asleep(get_player_activity()):
		request_player_activity_cancel()

func _interruption_prompt(activity: Dictionary) -> String:
	var definition = activity.get("interruption", {})
	if definition is Dictionary:
		return str(definition.get("prompt", "Activity interrupted."))
	return "Activity interrupted."

func _show_cancel_interruption(activity: Dictionary) -> void:
	if not ActivityConfirmation:
		resolve_player_activity_interruption("continue")
		return
	var verb: String = ACTIVITY_VERBS.get(str(activity.get("type", "")), "")
	ActivityConfirmation.show_confirm(
		"Confirm: Stop %s?" % verb if verb else _interruption_prompt(activity),
		[
			{"label": "No", "callback": resolve_player_activity_interruption.bind("continue")},
			{"label": "Yes", "callback": resolve_player_activity_interruption.bind("stop")},
		]
	)

func _show_trouble_sleeping(activity: Dictionary) -> void:
	ActivityConfirmation.show_confirm(
		_interruption_prompt(activity),
		[
			{"label": "Stop trying to fall asleep and get up.", "callback": resolve_player_activity_interruption.bind("stop")},
			{"label": "Continue trying to fall asleep.", "callback": resolve_player_activity_interruption.bind("continue")},
			{"label": "Continue trying to fall asleep and don't ask again.", "callback": resolve_player_activity_interruption.bind("ignore")},
		]
	)

func _show_attack_interruption(activity: Dictionary) -> void:
	if not ActivityConfirmation:
		resolve_player_activity_interruption("continue")
		return
	ActivityConfirmation.show_confirm(
		_interruption_prompt(activity),
		[
			{"label": "Stop %s" % ACTIVITY_VERBS[str(activity["type"])], "callback": resolve_player_activity_interruption.bind("stop")},
			{"label": "Continue", "callback": resolve_player_activity_interruption.bind("continue")},
			{"label": "Continue and ignore attacks", "callback": resolve_player_activity_interruption.bind("ignore")},
		]
	)

func _show_threat_interruption(activity: Dictionary) -> void:
	var threat: Dictionary = activity.get("threat", {})
	var text := _interruption_prompt(activity) if threat.is_empty() else _threat_text(threat)
	EventBus.post("threat", text if threat.is_empty() else _threat_text(threat, true), activity)
	ActivityConfirmation.show_confirm(
		"%s Keep %s?" % [text, ACTIVITY_VERBS.get(str(activity.get("type", "")), "going")],
		[
			{"label": "No", "callback": resolve_player_activity_interruption.bind("stop")},
			{"label": "Yes", "callback": resolve_player_activity_interruption.bind("continue")},
			{"label": "Yes, and ignore hostiles", "callback": resolve_player_activity_interruption.bind("ignore")},
		]
	)

func _threat_text(threat: Dictionary, with_place: bool = false) -> String:
	var text := "%s %s" % [threat["name"], "is close" if bool(threat["close"]) else "spotted"]
	if with_place:
		var distance := int(threat["distance"])
		text += ", %d %s to the %s" % [distance, "tile" if distance == 1 else "tiles", _direction_name(threat["offset"])]
	text += "."
	var visible_count := int(threat["visible_count"])
	if visible_count > 1:
		text += " %d threats in view." % visible_count
	return text

func _direction_name(offset: Vector2i) -> String:
	return DIRECTION_NAMES[posmod(roundi(Vector2(offset).angle() / (PI / 4.0)), DIRECTION_NAMES.size())]

func _show_generic_interruption(activity: Dictionary) -> void:
	if not ActivityConfirmation:
		resolve_player_activity_interruption("continue")
		return
	var actions: Array = [
		{"label": "Stop", "callback": resolve_player_activity_interruption.bind("stop")},
		{"label": "Continue", "callback": resolve_player_activity_interruption.bind("continue")},
	]
	var definition = activity.get("interruption", {})
	if definition is Dictionary and bool(definition.get("allow_ignore", false)):
		actions.append({"label": "Continue and ignore", "callback": resolve_player_activity_interruption.bind("ignore")})
	ActivityConfirmation.show_confirm(
		_interruption_prompt(activity),
		actions
	)

func _on_time_turn_passed() -> void:
	set_screen_tiles(_screen_tiles())
	update_townsfolk(TimeManager.total_turns, TimeManager.is_daytime())

# The tiles on screen, as offsets from the player.
func _screen_tiles() -> Rect2i:
	var renderer := get_renderer()
	var area: Rect2 = renderer.get_global_transform_with_canvas().affine_inverse() * get_viewport().get_visible_rect()
	var cell := float(renderer.get_cell_size())
	var from := (area.position / cell).floor()
	var to := (area.end / cell).ceil()
	return Rect2i(Vector2i(from), Vector2i(to - from))

func generate_world(location: Dictionary = {}) -> void:
	var startChunk: Vector2i = get_start_chunk()
	var regionSize: float = float(GameWorld.get_region_size())
	var regionChunks = get_region_chunk_ids(Vector2i(floori(startChunk.x / regionSize), floori(startChunk.y / regionSize)))
	var resolvedPlayerPos: Vector2i = _resolve_start_position(_get_chunk_center(startChunk), location, regionChunks)
	spawn_player(resolvedPlayerPos.x, resolvedPlayerPos.y, "human")
	set_calendar_turn(TimeManager.total_turns)
	init_world_bubble(resolvedPlayerPos, true)
	update_world_bubble(resolvedPlayerPos)
	update_townsfolk(TimeManager.total_turns, TimeManager.is_daytime())
	generated.emit(regionChunks)

func _resolve_start_position(fallback: Vector2i, location: Dictionary, regionChunks: Dictionary) -> Vector2i:
	var chunkIds: Array = _get_location_chunk_ids(location)
	if chunkIds.is_empty():
		return fallback

	var chunkMatch: Dictionary = _find_region_chunk_by_id(regionChunks, chunkIds, _world_pos_to_chunk_pos(fallback))
	if not bool(chunkMatch.get("found", false)):
		var displayName: String = str(location.get("display_name", "scenario location"))
		push_warning("Could not find %s chunk for scenario start; using fallback start." % displayName)
		return fallback

	return _get_chunk_center(chunkMatch.get("position", Vector2i.ZERO))

func _get_location_chunk_ids(location: Dictionary) -> Array:
	var chunkIds: Array = []
	var rawChunkIds = location.get("chunk_ids", [])
	if rawChunkIds is Array:
		for chunkId in rawChunkIds:
			chunkIds.append(str(chunkId))
	return chunkIds

func _find_region_chunk_by_id(regionChunks: Dictionary, chunkIds: Array, originChunk: Vector2i) -> Dictionary:
	if chunkIds.is_empty():
		return { "found": false }

	var chunkMatch: Dictionary = _get_matching_chunk_at(regionChunks, chunkIds, originChunk)
	if bool(chunkMatch.get("found", false)):
		return chunkMatch

	var maxRadius: int = _get_max_chunk_search_radius(regionChunks, originChunk)
	for radius in range(1, maxRadius + 1):
		chunkMatch = _find_matching_chunk_in_ring(regionChunks, chunkIds, originChunk, radius)
		if bool(chunkMatch.get("found", false)):
			return chunkMatch
	return { "found": false }

func _find_matching_chunk_in_ring(regionChunks: Dictionary, chunkIds: Array, originChunk: Vector2i, radius: int) -> Dictionary:
	var chunkMatch: Dictionary = {}
	var eastX: int = originChunk.x + radius
	for dy in range(1 - radius, radius + 1):
		chunkMatch = _get_matching_chunk_at(regionChunks, chunkIds, Vector2i(eastX, originChunk.y + dy))
		if bool(chunkMatch.get("found", false)):
			return chunkMatch

	var southY: int = originChunk.y + radius
	for dx in range(radius - 1, -radius - 1, -1):
		chunkMatch = _get_matching_chunk_at(regionChunks, chunkIds, Vector2i(originChunk.x + dx, southY))
		if bool(chunkMatch.get("found", false)):
			return chunkMatch

	var westX: int = originChunk.x - radius
	for dy in range(radius - 1, -radius - 1, -1):
		chunkMatch = _get_matching_chunk_at(regionChunks, chunkIds, Vector2i(westX, originChunk.y + dy))
		if bool(chunkMatch.get("found", false)):
			return chunkMatch

	var northY: int = originChunk.y - radius
	for dx in range(1 - radius, radius + 1):
		chunkMatch = _get_matching_chunk_at(regionChunks, chunkIds, Vector2i(originChunk.x + dx, northY))
		if bool(chunkMatch.get("found", false)):
			return chunkMatch
	return { "found": false }

func _get_matching_chunk_at(regionChunks: Dictionary, chunkIds: Array, chunkPos: Vector2i) -> Dictionary:
	var key: int = GameWorld.pack_coords(chunkPos.x, chunkPos.y)
	if not regionChunks.has(key):
		return { "found": false }
	if not chunkIds.has(str(regionChunks[key])):
		return { "found": false }
	return {
		"found": true,
		"position": chunkPos,
	}

func _get_max_chunk_search_radius(regionChunks: Dictionary, originChunk: Vector2i) -> int:
	var maxRadius: int = 0
	var keys: Array = regionChunks.keys()
	for key in keys:
		var chunkPos: Vector2i = GameWorld.unpack_coords(int(key))
		var radius: int = maxi(absi(chunkPos.x - originChunk.x), absi(chunkPos.y - originChunk.y))
		maxRadius = maxi(maxRadius, radius)
	return maxRadius

func _world_pos_to_chunk_pos(worldPos: Vector2i) -> Vector2i:
	var chunkSize: float = float(GameWorld.get_chunk_size())
	return Vector2i(
		int(floor(float(worldPos.x) / chunkSize)),
		int(floor(float(worldPos.y) / chunkSize))
	)

func _get_chunk_center(chunkPos: Vector2i) -> Vector2i:
	var chunkSize: int = int(GameWorld.get_chunk_size())
	var halfChunkSize: int = int(chunkSize / 2)
	return Vector2i(
		chunkPos.x * chunkSize + halfChunkSize,
		chunkPos.y * chunkSize + halfChunkSize
	)

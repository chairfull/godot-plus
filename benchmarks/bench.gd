extends Node3D
## Synthetic benchmark scenes. No external assets; deterministic.
## Run: <godot> --path benchmarks -- --bench=crowd [--frames=600] [--warmup=60]

var bench_name := "boot"
var frames_target := 600
var warmup_target := 60

var _frame := 0
var _deltas: Array[float] = []
var _actors: Array[Node3D] = []
var _actor_base: Array[Vector3] = []
var _time := 0.0


func _ready() -> void:
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--bench="):
			bench_name = arg.trim_prefix("--bench=")
		elif arg.begins_with("--frames="):
			frames_target = maxi(1, int(arg.trim_prefix("--frames=")))
		elif arg.begins_with("--warmup="):
			warmup_target = maxi(0, int(arg.trim_prefix("--warmup=")))
	seed(12345)
	_common()
	match bench_name:
		"crowd":
			_crowd()
		"interior":
			_interior()
		"overdraw":
			_overdraw()
		"closeup":
			_closeup()
		"boot":
			pass
		_:
			printerr("unknown bench: ", bench_name)
			get_tree().quit(2)


func _process(delta: float) -> void:
	_time += delta
	for i in _actors.size():
		var a := _actors[i]
		a.position = _actor_base[i] + Vector3(0.0, absf(sin(_time * 3.0 + float(i) * 0.37)) * 0.25, 0.0)
		a.rotation.y = sin(_time * 0.9 + float(i) * 0.11) * 0.6
	if _frame >= warmup_target:
		_deltas.append(delta * 1000.0)
		if _deltas.size() >= frames_target:
			_report()
			return
	_frame += 1


func _report() -> void:
	var sorted: Array[float] = []
	sorted.assign(_deltas)
	sorted.sort()
	var total := 0.0
	for d in sorted:
		total += d
	var mean: float = total / float(sorted.size())
	var p95: float = sorted[clampi(int(ceil(0.95 * float(sorted.size()))) - 1, 0, sorted.size() - 1)]
	var result := {
		"scene": bench_name,
		"frames": sorted.size(),
		"mean_ms": snappedf(mean, 0.001),
		"p95_ms": snappedf(p95, 0.001),
		"draw_calls": int(Performance.get_monitor(Performance.RENDER_TOTAL_DRAW_CALLS_IN_FRAME)),
	}
	print("BENCH ", JSON.stringify(result))
	get_tree().quit(0)


# --- scene building -------------------------------------------------------

func _common() -> void:
	var cam := Camera3D.new()
	cam.position = Vector3(0.0, 2.0, 11.0)
	add_child(cam)
	cam.look_at(Vector3(0.0, 1.2, 0.0))
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-50.0, -30.0, 0.0)
	add_child(sun)
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.08, 0.09, 0.12)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(0.35, 0.38, 0.45)
	env.ambient_light_energy = 0.6
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)


func _mat(color: Color) -> StandardMaterial3D:
	var m := StandardMaterial3D.new()
	m.albedo_color = color
	return m


func _box(pos: Vector3, size: Vector3, color: Color) -> void:
	var mesh := BoxMesh.new()
	mesh.size = size
	mesh.material = _mat(color)
	var mi := MeshInstance3D.new()
	mi.mesh = mesh
	mi.position = pos
	add_child(mi)


func _crowd() -> void:
	# v0 proxy: scene-tree + draw-call cost of 200 animated actors.
	# Real skinned characters replace this when the character
	# runtime slice lands.
	_box(Vector3(0.0, -0.1, 0.0), Vector3(30.0, 0.2, 20.0), Color(0.25, 0.28, 0.25))
	var capsule := CapsuleMesh.new()
	capsule.radius = 0.32
	capsule.height = 1.7
	capsule.radial_segments = 12
	capsule.rings = 6
	var mats: Array[Material] = []
	for i in 8:
		mats.append(_mat(Color.from_hsv(float(i) / 8.0, 0.55, 0.8)))
	for row in 10:
		for col in 20:
			var actor := Node3D.new()
			var base := Vector3((float(col) - 9.5) * 1.15, 0.85, (float(row) - 4.5) * 1.3)
			actor.position = base
			var mi := MeshInstance3D.new()
			mi.mesh = capsule
			mi.material_override = mats[(row * 20 + col) % mats.size()]
			actor.add_child(mi)
			add_child(actor)
			_actors.append(actor)
			_actor_base.append(base)


func _interior() -> void:
	_box(Vector3(0.0, -0.1, 0.0), Vector3(24.0, 0.2, 18.0), Color(0.3, 0.27, 0.24))
	_box(Vector3(0.0, 5.1, 0.0), Vector3(24.0, 0.2, 18.0), Color(0.35, 0.33, 0.3))
	_box(Vector3(0.0, 2.5, -9.0), Vector3(24.0, 5.0, 0.2), Color(0.4, 0.36, 0.32))
	_box(Vector3(-12.0, 2.5, 0.0), Vector3(0.2, 5.0, 18.0), Color(0.38, 0.34, 0.3))
	_box(Vector3(12.0, 2.5, 0.0), Vector3(0.2, 5.0, 18.0), Color(0.38, 0.34, 0.3))
	for i in 24:
		_box(Vector3(randf_range(-10.0, 10.0), 1.0, randf_range(-7.0, 5.0)),
			Vector3(1.2, 2.0, 1.2), Color.from_hsv(randf(), 0.35, 0.65))
	for row in 8:
		for col in 8:
			var light := OmniLight3D.new()
			light.position = Vector3((float(col) - 3.5) * 2.8, 3.6, (float(row) - 3.5) * 2.0)
			light.light_color = Color.from_hsv(randf(), 0.45, 1.0)
			light.light_energy = 1.2
			light.omni_range = 6.0
			add_child(light)


func _overdraw() -> void:
	_box(Vector3(0.0, 1.5, -6.0), Vector3(20.0, 10.0, 0.2), Color(0.2, 0.22, 0.28))
	var quad := QuadMesh.new()
	quad.size = Vector2(7.0, 4.5)
	var mats: Array[Material] = []
	for i in 8:
		var m := _mat(Color.from_hsv(float(i) / 8.0, 0.6, 0.9, 0.08))
		m.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
		m.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
		mats.append(m)
	for i in 2000:
		var mi := MeshInstance3D.new()
		mi.mesh = quad
		mi.material_override = mats[i % mats.size()]
		mi.position = Vector3(randf_range(-3.0, 3.0), randf_range(0.0, 3.0),
			-5.0 + float(i) * 0.006)
		add_child(mi)


func _closeup() -> void:
	var body := CapsuleMesh.new()
	body.radius = 1.25
	body.height = 4.2
	body.radial_segments = 48
	body.rings = 24
	body.material = _mat(Color(0.75, 0.55, 0.45))
	var body_mi := MeshInstance3D.new()
	body_mi.mesh = body
	body_mi.position = Vector3(0.0, 0.4, 0.0)
	add_child(body_mi)
	var head := SphereMesh.new()
	head.radius = 1.1
	head.height = 2.2
	head.radial_segments = 64
	head.rings = 32
	head.material = _mat(Color(0.85, 0.65, 0.55))
	var head_mi := MeshInstance3D.new()
	head_mi.mesh = head
	head_mi.position = Vector3(0.0, 2.6, 0.0)
	add_child(head_mi)
	for i in 3:
		var light := OmniLight3D.new()
		light.position = Vector3(-4.0 + float(i) * 4.0, 3.5, 5.0)
		light.light_energy = 2.0
		light.omni_range = 14.0
		add_child(light)

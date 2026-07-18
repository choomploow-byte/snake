# Snake Built-ins 0.1.3

## 0.1.3 Server And Automation Namespaces

- `task`: `await`, `await_all`, `await_any`, `sleep`, `timer`, `cancel`,
  `on_cancel`, `supervise`, `worker_count`, `start`, `poll`, and `run`.
- `net.http`: request builder, CRUD start functions, test mocks, and buffered
  `start_get_stream`; responses provide `ok`, `json`, and `events`.
- `net.websocket`: awaitable connect plus callback/native socket methods.
- `sqlite`, `storage`, `cache`: database, local state, and process cache.
- `discord`: clients/mocks, router, guild config, webhooks, and interaction
  signature verification.
- `config`, `log`, `runtime`, `health`, `process`, `metrics`: production runtime
  operations.
- `http_server`, `events`, `scheduler`: services, deterministic events, and
  interval/cron work.

Native resources expose methods through values, so completions such as
`request.json_body`, `response.json`, `db.query`, `socket.on_message`, and
`server.route` are documented in the focused runtime guides.

Snake has no import statement. Built-ins are grouped by namespace.

The complete engine and standard-library contract is in
[game-engine.md](game-engine.md). Networking, JSON, and task limits are defined
in [networking.md](networking.md), [json.md](json.md), and [tasks.md](tasks.md).

## assertions

```snake
assert(condition)
assert.raises(zero_argument_function)
```

`assert` requires a `bool`. `assert.raises` calls a named zero-argument function and passes only when that function raises a Snake error. Failed assertions include source locations and make `SNK test` exit non-zero.

## explicit failure

```snake
fail(str("message"))
```

`fail` raises a catchable `explicit_failure`. See `error-handling.md`.

## console

```snake
console.print(value)
console.warn(value)
console.error(value)
console.clear()
console.input(prompt, lf(type, range?, validator?, fallback = value?))
```

Input converts text, checks an optional inclusive range, runs an optional named validator, and then returns the value. Invalid input retries unless a lazy same-typed fallback is present. See `input-validation.md`.

## str

```snake
str.len(value)
str.upper(value)
str.lower(value)
str.trim(value)
str.split(value, delimiter)
str.contains(value, search)
str.replace(value, search, replacement)
str.slice(value, start, end)
str.index_of(value, search)
```

String lengths and indices count UTF-8 code points. Case conversion currently
changes ASCII letters and preserves other code points.

## list

```snake
list.append(target, value)
list.remove(target, value)
list.insert(target, index, value)
list.length(value)
list.contains(value, search)
list.sort(target)
list.reverse(target)
list.slice(value, start, end)
```

Append, remove, insert, sort, and reverse mutate the shared list. Slice returns
a new list. Sort accepts homogeneous strings or numeric values and is stable.

## file

```snake
file.exists(path)
file.read(path)
file.write(path, content)
file.append(path, content)
file.delete(path)
```

Paths and content are `str` values.

## math

```snake
math.abs(value)
math.min(a, b)
math.max(a, b)
math.round(value)
math.floor(value)
math.ceil(value)
math.sqrt(value)
math.power(a, b)
math.pow(a, b)
math.clamp(value, minimum, maximum)
math.sin(value)
math.cos(value)
math.tan(value)
math.pi
math.e
```

## cpu.random

```snake
cpu.random.number(1 t 10)
cpu.random.float(float(0.0), float(1.0))
cpu.random.bool()
```

## time

```snake
time.wait(float(1.0))
time.now()
time.millis()
time.dt()
time.set_max_delta(seconds)
```

## input

```snake
input.keyDown("Left")
input.mouseX()
input.mouseY()
input.mouseDown(0)
input.is_key_down(Key.Left)
input.was_key_pressed(Key.Space)
input.was_key_released(Key.Space)
input.mouse_position()
input.is_mouse_down(MouseButton.Left)
input.was_mouse_pressed(MouseButton.Left)
input.mouse_wheel()
input.is_gamepad_connected(int(0))
input.is_button_down(int(0), GamepadButton.A)
input.was_button_pressed(int(0), GamepadButton.Start)
input.left_stick(int(0))
input.right_stick(int(0))
input.left_trigger(int(0))
input.right_trigger(int(0))
input.set_gamepad_deadzone(float(0.18))
```

The `Key`, `MouseButton`, and `GamepadButton` enums provide checked names. Input
edges are stable for one presented frame. XInput controller indices are 0 to 3.

## audio

```snake
audio.beep(440, float(0.25))
sound = audio.load_sound(str("assets/jump.wav"))
music = audio.load_music(str("assets/theme.mp3"))
audio.play(sound)
audio.play_music(music, loop=true)
audio.set_volume(music, float(0.6))
audio.pause(music)
audio.resume(music)
audio.stop(music)
```

Snake decodes PCM WAV sound effects and streams MP3 music through the Windows
audio stack. Resources are loaded lazily and released on shutdown.

## render2d

```snake
render2d.open(800, 600, "Title")
render2d.title("Title")
render2d.clear(20, 20, 30)
render2d.rectangle(x, y, w, h, r, g, b)
render2d.circle(x, y, radius, r, g, b)
render2d.line(x1, y1, x2, y2, r, g, b)
render2d.triangle(x1, y1, x2, y2, x3, y3, r, g, b)
render2d.text(x, y, "text", r, g, b)
render2d.loadImage("image.bmp")
render2d.drawImage(image, x, y)
texture = render2d.load_texture("image.png")
render2d.draw_sprite(texture, x, y)
font = render2d.load_font("font.ttf", int(24))
render2d.draw_text(font, "Score", x, y, "white")
render2d.measure_text(font, "Score")
render2d.rectangles_overlap(ax, ay, aw, ah, bx, by, bw, bh)
render2d.circle_overlap(ax, ay, ar, bx, by, br)
render2d.present()
render2d.deltaTime()
render2d.keyDown("A")
render2d.mouseX()
render2d.mouseY()
render2d.mouseDown(0)
render2d.closeRequested()
render2d.isOpen()
render2d.close()
```

The 2D renderer opens a native Win32 window and draws through a GDI back buffer.
Textures decode PNG and BMP with alpha, sprites support source rectangles,
scaling, rotation, origins, and tinting, and fonts use cached TTF resources.

## render3d

```snake
render3d.open(800, 600, "Cube")
render3d.createScene()
render3d.createCamera(float(70.0))
cube = render3d.createCube(float(1.4))
mesh = render3d.load_mesh("assets/model.obj")
model = render3d.create_model(mesh)
render3d.setPosition(cube, float(0.0), float(0.0), float(0.0))
render3d.setRotation(cube, x, y, z)
render3d.setScale(cube, float(1.0), float(1.0), float(1.0))
render3d.setMaterialColor(cube, 50, 190, 240)
render3d.setDirectionalLight(float(-0.4), float(-1.0), float(0.6))
render3d.render()
render3d.closeRequested()
render3d.isOpen()
render3d.close()
```

The 3D renderer uses Direct3D 11, a depth buffer, built-in shaders, cubes, and
validated Wavefront OBJ meshes. See [game-engine.md](game-engine.md) for the OBJ
subset and resource lifetime.

## Dictionaries

`dict()` creates a mutable insertion-ordered dictionary. Keys are `str` in this version. Methods are `set(key, value)`, `get(key)`, `contains(key)`, `remove(key)`, `keys()`, and `values()`. Updating an existing key keeps its position; removing and adding it again places it at the end. `keys()` and `values()` return list snapshots. A missing `get` raises a runtime name error, so use `contains` when absence is expected.

## Tuples

`tuple(...)` creates a fixed, heterogeneous return group. Tuples are immutable and intentionally restricted to function returns and destructuring:

```snake
fn bounds() -> tuple then:
    return tuple(int(2), int(9))

low, high = bounds()
```

`SNK check` verifies destructuring arity, including tuple-returning function calls. Tuples cannot be assigned to an ordinary variable, passed as parameters, or stored in dictionaries.

## JSON

```snake
value = json.parse(text)
text = json.stringify(value, true)
```

JSON objects map to insertion-ordered dictionaries and arrays map to lists.
Malformed UTF-8, duplicate keys, bad escapes, excessive nesting, oversized
documents, and cyclic stringify inputs raise catchable `json` errors.

## HTTP

```snake
response = net.http.get(url, dict(), int(10000))
response = net.http.post(url, body, headers, int(10000))
handle = net.http.start_get(url, dict(), int(10000))
handle = net.http.start_post(url, body, headers, int(10000))
net.http.is_done(handle)
net.http.result(handle)
net.http.cancel(handle)
```

Responses expose `status`, `headers`, and `body`. WinHTTP provides proxy,
redirect, decompression, and normal TLS certificate validation. Asynchronous
requests use a bounded four-worker pool and retained handles are capped.

## WebSockets

```snake
socket = net.websocket.connect(url, int(10000))
net.websocket.is_open(socket)
net.websocket.send_text(socket, text)
net.websocket.send_binary(socket, bytes)
message = net.websocket.receive(socket)
net.websocket.close(socket)
```

Messages expose `kind`, `text`, and integer-byte `data`. Receive is synchronous
The legacy synchronous receive cannot run inside a cooperative task. Use
`socket.start_receive()` and `task.await(...)` instead.

## Cooperative tasks

```snake
handle = task.start(worker)
task.wait(float(0.25))
task.yield()
task.await_http(request)
task.poll()
task.run()
task.cancel(handle)
task.is_done(handle)
```

Tasks are stackless, single-threaded, and deterministic. A task function must be
zero-argument and return `void`; wait, yield, and await calls must be direct
statements. See [tasks.md](tasks.md).

## Process input

```snake
args.count()
args.get(int(0), fallback = str("default"))
env.has(str("NAME"))
env.get(str("NAME"), fallback = str("default"))
```

Arguments follow `--` on `SNK run`. Environment access is read-only and lazy
fallback expressions run only when the requested value is absent.

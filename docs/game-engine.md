# Game Engine Foundations

Phase 3 adds frame-based input, frame timing, decoded 2D assets, dynamic OBJ meshes, native audio resources, collision helpers, and the standard-library operations needed by real games.

## Frame Loop

`render2d.present()` and `render3d.render()` finish the current frame and capture input/timing state for the next frame. Input queries never block.

```snake
while render2d.isOpen() and not render2d.closeRequested() then:
    delta = time.dt()
    if input.is_key_down(Key.Right) then:
        player_x += speed * delta
    render2d.present()
```

`time.dt()` returns monotonic seconds as `float`. It is `0.0` before the first engine frame. Deltas are clamped to `0.1` seconds by default so a pause, window drag, or breakpoint does not cause extreme movement. Change the cap with `time.set_max_delta(seconds)`; accepted values are greater than `0.0` and at most `1.0`.

## Keyboard And Mouse

Canonical code uses the checked built-in enums. Strings remain supported for compatibility and are validated at runtime.

```snake
input.is_key_down(Key.Space)
input.was_key_pressed(Key.Escape)
input.was_key_released(Key.W)
input.mouse_position()
input.is_mouse_down(MouseButton.Left)
input.was_mouse_pressed(MouseButton.Right)
input.was_mouse_released(MouseButton.Middle)
input.mouse_wheel()
```

`is_*_down` means held in the current frame. `was_*_pressed` means up in the previous frame and down now. `was_*_released` means down in the previous frame and up now. Wheel movement is measured in wheel steps for the current frame.

Checked key names include letters, digits, arrows, Space, Escape, Enter, Shift, Control, Alt, Tab, Backspace, navigation keys, Delete, Insert, and F1 through F12.

## Controllers

Snake supports XInput controller indices `0` through `3`:

```snake
input.is_gamepad_connected(int(0))
input.is_button_down(int(0), GamepadButton.A)
input.was_button_pressed(int(0), GamepadButton.Start)
input.left_stick(int(0))
input.right_trigger(int(0))
```

Sticks return `[x, y]`; triggers return `float` from `0.0` through `1.0`. The default dead zone is `0.18`; set it with `input.set_gamepad_deadzone(value)`. Querying controls on a disconnected controller is an error. Connection checks are always safe.

## Textures And Sprites

`render2d.load_texture(path)` decodes PNG or BMP data, preserves alpha, and caches each resolved path. Paths are relative to the `.snk` source file. The same path returns the same texture handle and is not reloaded each frame.

```snake
texture = render2d.load_texture(str("assets/hero.png"))
render2d.draw_sprite(texture, float(32.0), float(64.0))
```

Pass an `object()` as the fourth argument for options:

```snake
options = object()
options.width = float(96.0)
options.height = float(96.0)
options.rotation = float(15.0)
options.origin_x = float(48.0)
options.origin_y = float(48.0)
options.source_x = float(64.0)
options.source_y = float(0.0)
options.source_width = float(64.0)
options.source_height = float(64.0)
options.tint_r = int(255)
options.tint_g = int(220)
options.tint_b = int(220)
options.tint_a = int(255)
render2d.draw_sprite(texture, x, y, options)
```

Handles are process-local integers. Graphics resources are released by `render2d.close()`.

## Fonts And Text

`render2d.load_font(path, pixel_size)` loads TTF data. Matching path/size pairs reuse one cached resource.

```snake
font = render2d.load_font(str("C:/Windows/Fonts/segoeui.ttf"), int(24))
size = render2d.measure_text(font, str("Score: 10"))
render2d.draw_text(font, str("Score: 10"), float(10.0), float(10.0), str("white"))
```

`measure_text` returns `[width, height]`. Named colours are `white`, `black`, `red`, `green`, `blue`, `yellow`, `cyan`, and `magenta`. RGB and optional alpha channels may be passed instead of a name.

## OBJ Meshes

```snake
mesh = render3d.load_mesh(str("assets/ship.obj"))
model = render3d.create_model(mesh)
```

The OBJ loader accepts positions, texture coordinates, normals, triangle faces, quad triangulation, positive indices, object/group labels, and smoothing labels. Missing normals are generated per face. Bounds and malformed records are validated before GPU upload. Mesh buffers are uploaded once and reused by models.

This version rejects negative/relative indices, polygons with more than four vertices, material libraries, and `usemtl`. It does not silently substitute a cube.

## Audio

```snake
sound = audio.load_sound(str("assets/jump.wav"))
audio.play(sound)

music = audio.load_music(str("assets/theme.mp3"))
audio.play_music(music, loop=true)
audio.set_volume(music, float(0.6))
audio.pause(music)
audio.resume(music)
audio.stop(music)
```

Sound effects are decoded 8-bit or 16-bit PCM WAV samples retained in memory. Music uses Windows MCI to stream MP3 data instead of loading the entire track. Audio initializes only when an audio function is used. Volume is from `0.0` through `1.0`; playback resources are released on shutdown.

## Collision Helpers

The helpers are pure and work without a rendering window:

```snake
hit = render2d.rectangles_overlap(ax, ay, aw, ah, bx, by, bw, bh)
touching = render2d.circle_overlap(ax, ay, ar, bx, by, br)
```

Edge touching counts as overlap. Negative sizes or radii are rejected.

## Standard Library

Math adds `sqrt`, `pow`, `power`, `abs`, `floor`, `ceil`, `round`, `min`, `max`, `clamp`, `sin`, `cos`, `tan`, `math.pi`, and `math.e`.

Strings add `str.upper`, `str.lower`, `str.trim`, `str.split`, `str.contains`, `str.replace`, `str.slice`, and `str.index_of`. String indices and lengths count UTF-8 code points. Case conversion currently changes ASCII letters and leaves other code points unchanged.

Lists add `list.append`, `list.remove`, `list.insert`, `list.length`, `list.contains`, `list.sort`, `list.reverse`, and `list.slice`. Append, remove, insert, sort, and reverse mutate the shared list value. Slice returns a new list. Sort accepts homogeneous strings or numeric values and is stable.

## Examples

- `examples/phase3_sprite_game.snk`
- `examples/phase3_mesh_demo.snk`
- `examples/phase3_audio_demo.snk`

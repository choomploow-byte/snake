# Snake Built-ins 0.1

Snake has no import statement. Built-ins are grouped by namespace.

## console

```snake
console.print(value)
console.warn(value)
console.error(value)
console.clear()
console.input(prompt, lf(type))
```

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
math.sin(value)
math.cos(value)
math.tan(value)
math.pi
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
```

## input

```snake
input.keyDown("Left")
input.mouseX()
input.mouseY()
input.mouseDown(0)
```

Mouse button `0` is left, `1` is right, and `2` is middle.

## audio

```snake
audio.beep(440, float(0.25))
```

On Windows this uses the native `Beep` API.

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

The 2D renderer opens a native Win32 window and draws through a GDI back buffer. Image loading supports BMP files in 0.1.

## render3d

```snake
render3d.open(800, 600, "Cube")
render3d.createScene()
render3d.createCamera(float(70.0))
cube = render3d.createCube(float(1.4))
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

The 3D renderer uses Direct3D 11, a depth buffer, built-in shaders, and a cube mesh.

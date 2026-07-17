# Snake Branding

The official branding images supplied for Snake are stored without replacement:

```text
assets\branding\snake-documentation.png
assets\branding\snake-icon-source.png
```

Derived icon assets live in:

```text
assets\icons
```

Regenerate them:

```powershell
powershell -ExecutionPolicy Bypass -File .\tools\build-icons.ps1
```

Generated icon sizes:

```text
16x16
24x24
32x32
48x48
64x64
128x128
256x256
```

`assets\icons\snake.ico` is a multi-resolution Windows icon used by `SNK.exe`, `.snk` file association, and editor packaging.

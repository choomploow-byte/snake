# Snake

Snake is a small standalone programming language implemented directly in C++20. Version 0.1 targets Windows 10 and Windows 11, 64-bit, and builds a native `SNK.exe`.

The project version is stored in the root `VERSION` file and is used by CMake and `SNK --version`.

## Build

Open a Visual Studio Developer PowerShell, or use the bundled Visual Studio CMake path:

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

The executable is created at:

```text
build\Release\SNK.exe
```

## Run

```powershell
SNK run examples\hello.snk
SNK check examples\guessing_game.snk
SNK format examples\functions.snk
SNK format examples\functions.snk --check
SNK documentation
SNK --update check
SNK version
SNK help
```

Preferred modern forms are:

```powershell
SNK --version
SNK --help
```

## Install For Current User

After building Release:

```powershell
powershell -ExecutionPolicy Bypass -File installer\install.ps1 -ExePath build\Release\SNK.exe
```

Uninstall:

```powershell
powershell -ExecutionPolicy Bypass -File installer\uninstall.ps1
```

The installer adds `SNK.exe` to the user PATH and associates `.snk` files with `SNK.exe run --pause-on-exit "%1"`.
It also installs local docs/assets/tools when run from this repository and registers the official Snake icon for `.snk` files.

## Setup Wizard EXE

Build the distributable setup wizard:

```powershell
cmake --build build --config Release --target SnakeSetup
```

The output is:

```text
build\Release\Snake-Setup-0.1.1-Windows-x64.exe
```

The setup wizard installs `SNK.exe`, `SnakeIDE.exe`, offline docs, examples, branding assets, updater metadata, Start menu shortcuts, `.snk` file association, and the VS Code extension when VS Code is installed. It adds the install folder to the user PATH so `SNK` works in new cmd and PowerShell windows from any directory.

## VS Code Editing

Snake includes a local VS Code extension in `tools\vscode-snake`.

Install or refresh it with:

```powershell
powershell -ExecutionPolicy Bypass -File .\tools\vscode-snake\install-extension.ps1
```

Restart VS Code and open a `.snk` file. The extension provides syntax highlighting, snippets, formatting, auto-complete, hovers, signature help, outline symbols, local go-to-definition, CodeLens run/check buttons, and diagnostics powered by `SNK check`.

## Branding Assets

Official branding assets are stored in:

```text
assets\branding
assets\icons
```

Regenerate derived PNG icon sizes and `snake.ico` with:

```powershell
powershell -ExecutionPolicy Bypass -File .\tools\build-icons.ps1
```

## Update Metadata

Development update metadata is stored at:

```text
updater\latest-windows-x64.metadata
```

Snake checks GitHub by default:

```text
https://raw.githubusercontent.com/choomploow-byte/snake/main/updater/latest-windows-x64.metadata
```

When a newer release exists, normal `run`, `check`, and `format` commands print an update notice. Install it with:

```powershell
SNK --update install
```

For testing, set `SNAKE_UPDATE_METADATA` to a local metadata file or `SNAKE_UPDATE_URL` to another HTTPS metadata URL. Set `SNAKE_NO_UPDATE_CHECK=1` to silence automatic notices.

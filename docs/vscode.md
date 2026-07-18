# Snake In VS Code

The local VS Code extension lives at:

```text
tools\vscode-snake
```

The setup wizard installs the packaged extension automatically when VS Code is
available. For a developer build, install or refresh it with:

```powershell
powershell -ExecutionPolicy Bypass -File .\tools\vscode-snake\install-extension.ps1
```

Restart VS Code afterward and open a `.snk` file.

## Features

- `.snk` file detection
- Syntax highlighting
- Comment handling for `~~`
- Snippets for core syntax, collections, tasks, networking, 2D, and 3D
- Format Document support
- Auto-complete for keywords, types, namespaces, built-ins, variables, and functions
- Hover docs for built-ins
- Signature help inside calls
- Outline symbols
- Go to definition for local variables and functions
- CodeLens buttons for running, checking, and testing the current file
- Live diagnostics from the native `SNK language-server`
- Breakpoints, pause/continue, step into/over/out, call stacks, locals, globals,
  and expandable object/list/dictionary/tuple values through `SNK debug-adapter`

## Commands

Use the Command Palette:

```text
Snake: Run Current File
Snake: Check Current File
Snake: Test Current File
Snake: Debug Current File
Snake: Restart Diagnostics
```

Press F5 or use **Snake: Debug Current File** to launch the active file. The
repository includes this example configuration:

```json
{
  "version": "0.2.0",
  "configurations": [
    {
      "type": "snake",
      "request": "launch",
      "name": "Debug Snake Program",
      "program": "${file}",
      "args": [],
      "headless": false,
      "stopOnEntry": true
    }
  ]
}
```

`program` may be a `.snk` file, project directory, or `snake.project` manifest.
See `docs\debugging.md` for debugger behavior and current limitations.

## Settings

If VS Code cannot find `SNK.exe`, set:

```json
{
  "snake.executablePath": "C:\\Users\\fuwuw\\OneDrive\\Documents\\snake\\build\\Release\\SNK.exe"
}
```

Normally this is unnecessary: the extension checks the configured path, the
workspace's Release and Debug builds, then `SNK.exe` on PATH. If the language
server cannot start, editor diagnostics automatically fall back to `SNK check`.

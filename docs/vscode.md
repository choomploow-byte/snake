# Snake In VS Code

The local VS Code extension lives at:

```text
tools\vscode-snake
```

Install it:

```powershell
powershell -ExecutionPolicy Bypass -File .\tools\vscode-snake\install-extension.ps1
```

Restart VS Code afterward.

## Features

- `.snk` file detection
- Syntax highlighting
- Comment handling for `~~`
- Snippets for printing, input, control flow, functions, 2D, and 3D
- Format Document support
- Auto-complete for keywords, types, namespaces, built-ins, variables, and functions
- Hover docs for built-ins
- Signature help inside calls
- Outline symbols
- Go to definition for local variables and functions
- CodeLens buttons for running and checking the current file
- Diagnostics from `SNK check`

## Commands

Use the Command Palette:

```text
Snake: Run Current File
Snake: Check Current File
Snake: Restart Diagnostics
```

## Settings

If VS Code cannot find `SNK.exe`, set:

```json
{
  "snake.executablePath": "C:\\Users\\fuwuw\\OneDrive\\Documents\\snake\\build\\Release\\SNK.exe"
}
```

Normally this is not needed when the Snake workspace is open, because the extension automatically checks `build\Release\SNK.exe`.

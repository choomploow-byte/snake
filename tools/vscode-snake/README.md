# Snake Language for VS Code

This extension adds editor support for Snake `.snk` files:

- Syntax highlighting
- Snippets
- Formatting
- Auto-complete for keywords, types, user names, and built-ins
- Hover documentation
- Signature help
- Outline symbols
- Go to definition for local variables and functions
- CodeLens buttons to run/check the current file
- Diagnostics powered by `SNK check`

The extension looks for `SNK.exe` in:

1. The `snake.executablePath` VS Code setting
2. `build/Release/SNK.exe` in the open workspace
3. `build/Debug/SNK.exe` in the open workspace
4. `SNK.exe` from PATH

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
- CodeLens actions to run, check, or test the current file
- Live parser and semantic diagnostics through `SNK language-server`
- Native breakpoints, stepping, call stacks, scopes, and expandable values
- Enum-member and assigned object-property completion
- Snake 0.1.3 server, async, storage, Discord, event, scheduler, and native-resource completions

The extension looks for `SNK.exe` in:

1. The `snake.executablePath` VS Code setting
2. `build/Release/SNK.exe` in the open workspace
3. `build/Debug/SNK.exe` in the open workspace
4. `SNK.exe` from PATH

Use **Snake: Debug Current File** or press F5 with a Snake file open. A
`launch.json` configuration may point `program` at either a `.snk` file or a
`snake.project` manifest. The extension launches `SNK debug-adapter` itself.

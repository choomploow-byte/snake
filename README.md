# Snake

Snake is a standalone programming language implemented directly in C++20.
Version 0.1.3 targets Windows 10 and Windows 11, 64-bit, and builds a native
`SNK.exe`.

The project version is stored in the root `VERSION` file and is used by CMake and `SNK --version`.

## Version 0.1.3

Snake 0.1.3 expands the original interpreter into a server and automation capable Windows language
toolchain:

- One awaitable model for HTTP, WebSockets, SQLite, and timers, with concurrent
  waits, cancellation cleanup, supervision, and event-loop-aware sleep.
- HTTP CRUD and request builders, callback WebSockets, SQLite, atomic KV/JSON
  files, TTL cache, and a testable Discord bot framework.
- Config loading, structured logging, graceful shutdown, health checks,
  process signals, metrics, async tests, and generated API documentation.
- A loopback-capable HTTP/REST server, Ed25519 Discord webhook verification,
  deterministic events, interval/cron scheduling, and SSE production/consumption.
- The existing graphics, projects, LSP, DAP, formatter, Snake IDE, setup wizard,
  PATH command, file association, and VS Code integration remain included.

See [the 0.1.3 release notes](docs/release-notes-0.1.3.md) and the focused guides
under `docs` for complete APIs, examples, limits, and verification details.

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

Projects use a `snake.project` manifest and need no imports:

```powershell
SNK check examples\project\snake.project
SNK run examples\project\snake.project
SNK build examples\project\snake.project
```

Headless tools and bots can receive arguments and use JSON, tasks, and networking:

```powershell
SNK run examples\phase5_headless_bot.snk --headless -- "My bot"
SNK run examples\phase5_async_http.snk --headless -- "https://example.com"
```

The Discord example includes 15 slash commands, rich embeds, quick-action
buttons, live polls, games, member/server utilities, statistics, and optional
welcome messages:

```powershell
$env:DISCORD_TOKEN = "YOUR_NEW_BOT_TOKEN"
$env:DISCORD_GUILD_ID = "YOUR_TEST_SERVER_ID"
SNK run examples\discord_bot.snk
```

`DISCORD_GUILD_ID` gives near-immediate command updates during development.
Optionally set `DISCORD_WELCOME_CHANNEL_ID`; welcome events require the Server
Members Intent in Discord's developer portal. The complete bot can be tested
without a token or network connection using:

```powershell
SNK run examples\discord_bot.snk --headless -- --self-test
```

## Run

```powershell
SNK run examples\hello.snk
SNK check examples\guessing_game.snk
SNK run examples\phase1_core.snk
SNK run examples\error_handling.snk
SNK test tests\phase1_language.snk
SNK test tests\phase2_language.snk
SNK test tests\phase6_debug.snk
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
build\Release\Snake-Setup-0.1.3-Windows-x64.exe
```

The setup wizard installs `SNK.exe`, `SnakeIDE.exe`, offline docs, examples, branding assets, updater metadata, Start menu shortcuts, `.snk` file association, and the VS Code extension when VS Code is installed. It adds the install folder to the user PATH so `SNK` works in new cmd and PowerShell windows from any directory.

Phase 3 game-engine examples:

```powershell
SNK run examples\phase3_sprite_game.snk
SNK run examples\phase3_mesh_demo.snk
SNK run examples\phase3_audio_demo.snk
SNK test tests\phase3_language.snk
```

See `docs\game-engine.md` for frame input, delta time, sprites, fonts, OBJ meshes, audio, collision, and standard-library behavior.

Other complete guides:

- `docs\project-format.md`: multi-file projects and portable builds
- `docs\json.md`: JSON mappings, limits, and errors
- `docs\tasks.md`: cooperative scheduling and async HTTP waits
- `docs\networking.md`: HTTP, WebSockets, TLS, limits, and benchmark method
- `docs\server-runtime.md`: HTTP services, webhooks, events, scheduling, health, and operations
- `docs\storage-discord.md`: SQLite, local persistence, cache, and Discord bots
- `docs\debugging.md`: runtime inspection and native DAP debugging
- `docs\vscode.md`: installation, LSP editing, formatting, and launch profiles

## VS Code Editing

Snake includes a local VS Code extension in `tools\vscode-snake`.

Install or refresh it with:

```powershell
powershell -ExecutionPolicy Bypass -File .\tools\vscode-snake\install-extension.ps1
```

Restart VS Code and open a `.snk` file. The extension provides syntax
highlighting, snippets, formatting, auto-complete, hovers, signature help,
outline symbols, local go-to-definition, Run/Check/Test actions, live native LSP
diagnostics, and a native debugger with breakpoints, stepping, call stacks,
scopes, and expandable values. See `docs\vscode.md` and `docs\debugging.md`.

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

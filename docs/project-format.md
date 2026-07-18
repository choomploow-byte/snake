# Snake Project Format

Snake projects use a simple line-based project file named `snake.project`.

Example:

```text
format=snake-project-v1
name=My Snake Project
entry=main.snk
sources=**/*.snk
assets=assets/**
window_width=800
window_height=600
build=debug
snake_version=0.1.3
```

Fields:

- `format`: must be `snake-project-v1`
- `name`: display name for tools
- `entry`: the `.snk` file to run
- `sources`: a project-relative glob. `*`, `?`, and recursive `**` are supported.
- `assets`: the project-relative asset root; a trailing `/**` is optional
- `window_width` and `window_height`: default window hints for tools
- `build`: project build profile hint
- `snake_version`: required Snake version

Run, check, test, or build the complete project:

```console
SNK run snake.project
SNK check snake.project
SNK test snake.project
SNK build snake.project
```

Source discovery is sorted by normalized project-relative path. Files other than the entry may contain `fn` and `enum` declarations only. This makes file scan order irrelevant and keeps all executable top-level code in one declared entry file. Duplicate names are checked across the merged project, and diagnostics retain the defining file's path and source line.

Asset-loading functions first resolve relative paths beneath the configured asset root, then accept project-root paths for compatibility with code such as `assets/hero.png`. Single `.snk` files continue to resolve assets relative to their own source file.

`SNK build` checks the complete project and creates a portable folder under `build/<project-name>` by default. It contains `SNK.exe`, `snake.project`, the selected sources, assets, and `run.cmd`. Use `--output <folder>` to choose another destination. Snake projects do not use imports or textual includes.

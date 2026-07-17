# Snake Project Format

Snake projects use a simple line-based project file named `snake.project`.

Example:

```text
format=snake-project-v1
name=My Snake Project
entry=main.snk
assets=assets
window_width=800
window_height=600
build=debug
snake_version=0.1.1
```

Fields:

- `format`: must be `snake-project-v1`
- `name`: display name for tools
- `entry`: the `.snk` file to run
- `assets`: project asset folder
- `window_width` and `window_height`: default window hints for tools
- `build`: project build profile hint
- `snake_version`: required Snake version

Snake 0.1 still executes one entry file. Project support is for tools, assets, editor workflows, and future build packaging; it does not introduce user-facing imports.

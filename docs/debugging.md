# Debugging Snake

Snake 0.1.3 includes runtime inspection, a native Debug Adapter Protocol (DAP)
server, and an official VS Code debugger. The setup wizard installs the VS Code
extension automatically when VS Code is found.

## VS Code

Open a `.snk` file and press F5, or run **Snake: Debug Current File**. The default
launch stops on the first executable statement. Add breakpoints in the editor
gutter and use the normal VS Code Continue, Pause, Step Into, Step Over, and Step
Out controls.

The debugger exposes:

- The active Snake call stack with source locations
- Local and global scopes
- Scalar values and type names
- Expandable object properties
- Expandable list, dictionary, and tuple values
- Runtime output and structured runtime failures

Use `.vscode/launch.json` when a program needs arguments, headless mode, or a
project manifest:

```json
{
  "type": "snake",
  "request": "launch",
  "name": "Debug Snake Project",
  "program": "${workspaceFolder}\\examples\\project\\snake.project",
  "args": ["player one"],
  "headless": false,
  "stopOnEntry": true
}
```

`program` accepts a `.snk` file, a project directory, or `snake.project`.
Arguments are exposed through `args.get(...)` exactly as they are for `SNK run`.

## Protocol Process

Editors start the adapter as a Content-Length framed stdio process:

```console
SNK debug-adapter
```

The adapter implements initialize, launch, source breakpoints,
configurationDone, threads, continue, pause, next, stepIn, stepOut, stackTrace,
scopes, variables, terminate, and disconnect. The runtime pauses only at Snake
statement boundaries, which keeps stepping and source mapping deterministic.

## Demonstration

Set breakpoints on the assignments inside `calculate` in
`examples/phase6_debug_demo.snk`. Step into the function, inspect `value`, then
step over to watch `doubled` and `result` enter the local scope.

## Current Limits

- Data breakpoints, conditional breakpoints, expression evaluation, and changing
  variables while paused are not implemented.
- Pausing occurs at the next Snake statement boundary; native built-ins are not
  interrupted mid-call.
- Cooperative task frames are not presented as independent debugger threads.

# Phase 6 Completion Report

Phase: Phase 6 - Debugging and editor tooling

Implemented:

- Stable statement and function source locations exposed through the interpreter.
- Runtime call-frame and lexical-scope inspection with typed values.
- A native Content-Length framed Debug Adapter Protocol server.
- Launching `.snk` files and complete `snake.project` projects.
- Source breakpoints, stop-on-entry, continue, pause, step into, step over, step
  out, call stacks, locals, globals, nested-value expansion, output, runtime
  errors, and clean termination.
- A native Language Server Protocol process with live diagnostics, hover,
  same-document definition lookup, and built-in autocomplete.
- An official VS Code extension wiring the TextMate grammar, LSP, DAP, formatter,
  snippets, commands, and launch configurations together.

Files added: `src/protocol/*`, `src/lsp/*`, `src/dap/*`, Phase 6 protocol and
debug tests, `examples/phase6_debug_demo.snk`, `docs/debugging.md`, and the root
VS Code launch configuration.

Files changed: interpreter/runtime inspection interfaces, CLI, CMake, native
tests, VS Code extension metadata/client code/snippets, README, and offline docs.

Tests added: JSON-RPC framing, LSP lifecycle/features, DAP lifecycle/runtime
inspection, a native Snake debug program, and end-to-end child-process LSP/DAP
smoke coverage.

Tests passed: 45/45 native C++ tests, the end-to-end LSP/DAP process smoke test,
and 23/23 CTest targets in the final Release regression run.

Tests failed: 0 after fixes.

Known limitations:

- The LSP hover and definition implementation is intentionally minimal and
  single-document; project-wide indexing is not implemented.
- The debugger does not yet provide conditional/data breakpoints, expression
  evaluation, mutation of paused variables, or task frames as separate threads.
- Pause takes effect at the next Snake statement boundary and does not interrupt
  a blocking native built-in mid-call.

Manual verification steps: launched the Release LSP and DAP as child processes,
completed protocol initialization, received live diagnostics/completion/hover,
stopped on entry, stepped into `calculate`, inspected `value = 5`, stepped over,
continued, and received clean exit/termination events.

Next phase: no additional phase is specified; the remaining work is release
packaging and post-Phase-6 hardening.

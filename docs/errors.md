# Snake Errors

Snake reports syntax, type, name, runtime, file I/O, network, JSON, explicit-failure, assertion, and internal errors with source locations, the relevant source text, and a caret or underline covering the known source span.

Example:

```text
Snake Type Error in game.snk at line 2, column 1

    score = str("ten")
            ^~~~~~~~~~

'score' was defined as int, but this value is str.

Expected:
    score = int(...)
```

`SNK check` reports multiple independent semantic errors in one run when it can safely continue. Lexer and parser failures stop after the first error because continuing from malformed token or block structure is not yet reliable.

Invalid programs return a non-zero process exit code. Unexpected C++ exception details are not exposed to Snake programs.

File I/O, future network/JSON operations, and `fail(...)` are catchable with `try`/`catch`. Static diagnostics and programming/runtime errors are deliberately uncatchable. See `error-handling.md`.

New subsystem categories use one shared vocabulary: `network`, `timeout`,
`json`, `validation`, `storage`, `cancelled`, `discord_api`, and
`rate_limited`. Explicit `fail(...)` remains `explicit_failure`. Category text
is available as `err.category` in every catch block.

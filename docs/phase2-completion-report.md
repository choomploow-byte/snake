# Phase 2 Completion Report

Phase: Phase 2 - Input validation and recoverable errors

Implemented:

- Inclusive `lf(int, minimum t maximum)` and `lf(float, minimum t maximum)` validation with friendly retry messages.
- User-defined `lf` validators checked for exactly one matching parameter and a `bool` return type.
- Lazy, same-typed `fallback=...` expressions for conversion, range, and validator rejection.
- Combined validation in the documented order: conversion, range, validator, accepted value, then fallback or retry.
- Multiline calls by suppressing indentation/newline tokens inside grouped expressions.
- Numeric range runtime values while preserving integer-only iteration and random-number ranges.
- `try then:` / `catch err then:` with lexical catch bindings and structured `error` values.
- Catchable `file_io`, reserved `network` and `json`, and `explicit_failure` categories. `fail(str)` raises an explicit catchable failure.
- `err.message`, `err.category`, `err.file`, `err.line`, and `err.column` fields.
- Static/type errors and ordinary programming runtime errors remain uncatchable.
- File read/write/append/delete failures now use the catchable file I/O category.
- Unicode code-point-aware `str.len`, required by the custom-validator acceptance program.
- VS Code highlighting, snippets, completion, hover/signature metadata, catch-variable field completion, and diagnostic parsing for the new syntax.
- Structured-value schema syntax and validation behavior designed and documented for later JSON implementation.

Files added:

- `docs/input-validation.md`
- `docs/error-handling.md`
- `docs/schema-design.md`
- `docs/phase2-completion-report.md`
- `examples/validated_input.snk`
- `examples/custom_validator_input.snk`
- `examples/error_handling.snk`
- `tests/phase2_language.snk`

Files changed:

- Lexer, tokens, parser, AST, semantic analyzer, interpreter, runtime values, built-ins, diagnostics, formatter, CMake tests, general language documentation, offline documentation, packaging inputs, and VS Code extension files.

Tests added:

- C++ tests for integer/float ranges, retries, validator contracts and execution order, lazy fallbacks, combined validation, multiline calls, Unicode string length, catchable error fields, file I/O errors, explicit failure, and uncatchable programming errors.
- Three native Snake test functions for explicit failures, source locations, and `assert.raises` compatibility.
- CTest targets for the Phase 2 native suite and runnable error-handling example.

Tests passed:

- 33 of 33 C++ test-runner cases.
- 3 of 3 Phase 2 native Snake tests.
- 13 of 13 CTest targets, including existing 2D/3D smoke tests, Phase 1 compatibility tests, and CLI checks.
- All Phase 2 examples passed `SNK check`; the error-handling example ran with the expected `file_io` recovery output.
- VS Code extension JavaScript syntax and all edited JSON files validated successfully.

Tests failed: 0 after final verification.

Known limitations:

- The schema system is designed and documented but is not executable yet. `schema`, `dict`, JSON parsing, and `lf(object, SchemaName)` remain unsupported until their scheduled phases.
- `network` and `json` are reserved catchable categories, but no networking or JSON built-ins exist yet.
- Phase 2 ranges inside `lf` require endpoint types that exactly match the requested numeric type.
- Validator references must name an already-declared function; anonymous functions and closures are not implemented.
- The end-user setup ships examples and documentation, but repository test sources remain development-only.

Manual verification steps:

```powershell
SNK check examples\validated_input.snk
SNK check examples\custom_validator_input.snk
SNK run examples\error_handling.snk
SNK test tests\phase2_language.snk
```

Installer verification:

- Built `Snake-Setup-0.1.1-Windows-x64.exe` and installed it silently for the current Windows user.
- Confirmed the installed `SNK.exe` hash matches the tested Release build.
- Confirmed the IDE, offline documentation, Phase 2 examples, and VS Code extension source are installed.
- Confirmed the install directory is registered in the user PATH.
- Confirmed `SNK --version` works from cmd and PowerShell.
- Confirmed VS Code reports `snake.snake-language@0.1.1` installed.

Rendering status:

- Compiled: yes.
- Automatically tested: existing 2D and 3D smoke tests passed.
- Manually launched for this phase: no; rendering behavior was not changed.
- Visually verified for this phase: no; no new rendering feature is claimed.

Next phase: Phase 3 - non-blocking input, delta time, textures, sprites, dynamic OBJ meshes, standard-library expansion, controllers, audio, collision helpers, and text rendering.

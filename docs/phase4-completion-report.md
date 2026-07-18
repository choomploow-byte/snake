# Phase 4 Completion Report

Phase: Phase 4 - Project scaling

Implemented:

- Deterministic `snake.project` loading with one entry, recursive source globs, validated configuration, and no user-facing imports.
- Cross-file function and enum checking with duplicate-name detection and original source locations.
- Project asset-root resolution while preserving single-file source-relative paths.
- `SNK run`, `check`, `test`, and `build` support for project files or project directories.
- Portable build folders containing the runtime, manifest, selected sources, assets, and launcher.
- Insertion-ordered `dict` values and their six instance methods.
- Return-only immutable `tuple` values, destructuring assignment, and check-time arity validation.

Files added:

- `src/project/Project.h`, `src/project/Project.cpp`
- `examples/project/library.snk`
- `tests/phase4_language.snk`

Files changed: runtime values, parser/AST, semantic analyzer, interpreter, built-ins, CLI, CMake, project example, memory and project documentation.

Tests added: two C++ tests plus four Phase 4 CTest entries and two native Snake tests.

Tests passed: 39/39 C++ tests and 19/19 CTest targets; Phase 4 project check,
run, native test, bundle build, and bundled execution passed.

Tests failed: 0.

Known limitations:

- Dictionary keys are `str` only.
- Project library files intentionally allow only `fn` and `enum`; project-global executable initialization belongs in the entry file.
- Tuples are not general first-class collections and have no indexing or mutation API.
- Source patterns support wildcard matching but not brace expansion or negated globs.

Manual verification steps: ran the multi-file example, built a portable folder, and ran that folder's copied runtime against its copied project.

Next phase: Phase 5 - cooperative tasks, JSON, networking, headless execution, and process inputs.

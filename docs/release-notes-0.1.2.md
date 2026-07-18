# Snake 0.1.2 Release Notes

Snake 0.1.2 is the first release containing the complete Phase 3 through Phase 6
expansion and the repaired Windows setup experience.

## Language And Runtime

- Typed `lf(...)` input ranges, validators, lazy fallbacks, and friendly retries.
- Compound assignments, general `++` joining, typed objects, constants, enums,
  collection loops, catchable errors, assertions, and native test discovery.
- Insertion-ordered dictionaries, immutable tuple returns, and atomic
  destructuring.
- Stable source ranges and multiple safe diagnostics from `SNK check`.

## Engine And Standard Library

- Snapshot keyboard/mouse/controller input with one-frame edges and XInput.
- Clamped monotonic frame delta.
- Cached PNG/BMP textures, transformed/tinted sprites, cached TTF text, and text
  measurement.
- Validated Wavefront OBJ loading and reusable 3D models.
- PCM WAV sound effects, streamed MP3 music, volume/pause/resume/stop, and pure
  rectangle/circle collision helpers.
- Expanded math, string, and list APIs.

## Projects And Automation

- Deterministic `snake.project` source discovery, cross-file checking, entry-file
  execution, project asset roots, and portable `SNK build` output.
- Bounded UTF-8 JSON with insertion-ordered object mapping.
- Native WinHTTP GET/POST, TLS validation, redirects, decompression, timeouts,
  payload caps, bounded asynchronous requests, and WebSocket text/binary support.
- Deterministic cooperative tasks, asynchronous HTTP waits, headless mode,
  positional arguments, and read-only environment access.

## Developer Experience

- Native runtime inspection and Debug Adapter Protocol service.
- Breakpoints, pause/continue, step into/over/out, call stacks, locals/globals,
  expandable objects and collections, runtime errors, and termination.
- Native Language Server Protocol diagnostics, hover, definition, and completion.
- Official VS Code syntax grammar, snippets, formatter, completion, hovers,
  navigation, commands, project launch profiles, and debugger integration.
- Repaired setup-wizard startup plus automatic per-user PATH, `.snk` association,
  IDE/docs/examples/shortcuts, and VS Code extension installation.

## Compatibility And Limits

Existing valid 0.1 programs remain supported. Project manifests should set
`snake_version=0.1.2` for this release.

- LSP hover/definition is minimal and same-document; project indexing is future
  work.
- Conditional/data breakpoints, debug expression evaluation, and paused variable
  mutation are not implemented.
- Asynchronous HTTP uses a bounded four-worker WinHTTP pool rather than direct
  IOCP integration.
- WebSocket receive is synchronous and cannot suspend a cooperative task.
- JSON schema syntax is documented but validation is not active.

## Verification

The Release configuration runs 45 native C++ checks and 23 CTest targets,
including rendering smoke tests, native Snake suites, project build/run tests,
headless enforcement, and end-to-end child-process LSP/DAP sessions. Networking
methodology and measured 0.1.1 baseline results remain documented in
`phase5-completion-report.md`.

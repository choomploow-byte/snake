# Phase 3 Completion Report

Phase: Phase 3 - Game-engine foundations

Implemented:

- Shared once-per-frame input snapshots for held, pressed, and released keyboard/mouse state.
- Checked `Key`, `MouseButton`, and `GamepadButton` constants with validated string compatibility.
- XInput controller connection, buttons, sticks, triggers, indices, and configurable dead zone.
- Monotonic `time.dt()` with a configurable maximum delta and safe outside-loop behavior.
- GDI+ PNG/BMP decoding, alpha preservation, path caching, sprite sizing, rotation, origin, tint, and source rectangles.
- Cached private TTF loading, anti-aliased drawing, named/RGBA colours, and text measurement.
- Wavefront OBJ positions, texture coordinates, normals, generated normals, triangles, quad triangulation, bounds checking, GPU upload, and multiple model instances.
- In-memory PCM WAV sound resources and streamed Windows MCI MP3 music, including volume, loop, pause, resume, and stop.
- Pure inclusive rectangle and circle collision helpers.
- Required math, string, and list operations with documented list mutation/copy semantics.
- Corrected the existing D3D matrix multiplication convention so models rotate in place.
- Phase 3 VS Code completions, hovers, signatures, enum members, highlighting, and snippets.

Files added:

- `src/engine/FrameRuntime.h`, `src/engine/FrameRuntime.cpp`
- `src/audio/Audio.h`, `src/audio/Audio.cpp`
- `src/rendering3d/ObjLoader.h`, `src/rendering3d/ObjLoader.cpp`
- `docs/game-engine.md`, `docs/phase3-completion-report.md`
- `examples/phase3_sprite_game.snk`, `examples/phase3_mesh_demo.snk`, `examples/phase3_audio_demo.snk`
- `examples/assets/snake-sprite-sheet.png`, `examples/assets/chime.wav`, `examples/assets/ship.obj`
- `tests/phase3_language.snk`, `tests/phase3_render_assets.snk`, `tests/phase3_visual_smoke.cpp`
- `tools/generate-phase3-assets.ps1`

Tests passed:

- 37 of 37 C++ test-runner cases.
- 3 of 3 Phase 3 native Snake tests.
- 15 of 15 CTest targets, including decoded sprite/font and uploaded OBJ asset smoke tests.
- VS Code extension JavaScript and JSON metadata validation.
- PCM WAV demonstration ran and played through the native audio path.

Tests failed: 0 after final verification.

Visual verification:

- Transparent PNG pixels rendered over the 2D back buffer.
- Cached TTF text rendered and measured successfully.
- The custom OBJ asset was visibly nonblank, centered, lit, and rotating from its uploaded mesh buffers.
- The corrected transform was recaptured after fixing model orbiting.

Known limitations:

- String upper/lower case conversion currently changes ASCII letters and preserves other Unicode code points.
- OBJ negative indices, polygons above four vertices, and MTL materials are rejected.
- Streamed music is MP3 through Windows MCI; OGG is not supported in this version.
- PCM WAV sounds support 8-bit and 16-bit samples.
- Engine resource handles are process-local integers and are not serializable.

Next phase: Phase 4 - multi-file projects, configuration, cross-file checking, project-relative assets, build output, dictionaries, tuples, and destructuring.

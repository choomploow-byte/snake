# Phase 5 Completion Report

Phase: Phase 5 - Async and networking

Implemented:

- Single-threaded cooperative tasks with start, wait, yield, poll, run, cancellation, completion, and error propagation.
- Bounded asynchronous HTTP handles integrated with `task.await_http`.
- UTF-8 JSON parsing/stringification backed by insertion-ordered dictionaries and bounded by document, string, nesting, and item limits.
- Native WinHTTP GET/POST, request/response headers, status/body, TLS validation, redirects, decompression, timeouts, payload limits, and catchable errors.
- Native WinHTTP WebSocket upgrade, text/binary messages, bounded receive, automatic ping/pong handling, close handshake, and cleanup.
- `--headless`, optional headless audio, check-time visual rejection, script arguments, and read-only environment lookup with lazy `fallback=`.
- A repeatable end-to-end network benchmark harness.

Files added: `src/json/*`, `src/network/*`, three Phase 5 examples/tests, `docs/json.md`, `docs/networking.md`, `docs/tasks.md`, and benchmark files under `tools`.

Files changed: interpreter runtime context/scheduler, semantic analyzer, built-ins, CLI, tests, and CMake.

Tests added: four C++ Phase 5 tests, three native Snake tests, and three Phase 5 CTest entries.

Tests passed: 43/43 C++ tests, 3/3 native Snake Phase 5 tests, and 22/22
CTest targets at the end of Phase 5.

Tests failed: 0 after fixes.

Networking verification:

- Local HTTP server: GET, POST, headers/body/status, timeout, payload cap, interrupted response, and four concurrent asynchronous requests.
- TLS server: `https://example.com` returned HTTP 200 through Snake.
- Invalid certificate: `https://expired.badssl.com` was rejected by WinHTTP with error 12175.
- WebSocket server: local upgrade, masked client text, echoed UTF-8 message, and close handshake.

Benchmark smoke run (2026-07-17): Snake 0.1.1 Release, Windows 11 Home 10.0.26200, AMD Ryzen 9 8940HX, 32 logical processors, five loopback requests at concurrency two. The harness reported 5.09 process requests/second, p50 155.67 ms, p95/p99 676.20 ms, 13,733,888 peak process bytes, and 0.078 total CPU seconds. Each sample launched one `SNK` process and made one native GET, so these figures measure full CLI startup plus networking and are not an in-process throughput claim.

Known limitations:

- Direct IOCP integration is not implemented or claimed; asynchronous HTTP uses a bounded four-worker runtime over WinHTTP.
- WebSocket receive remains synchronous and cannot run inside a cooperative task.
- Task waits are stackless direct statements; task functions accept no parameters and return no value.
- JSON schema validation remains designed but inactive.
- The benchmark harness includes process startup; only the five-request smoke result above has been measured, so no large-capacity result is claimed.

Manual verification steps: ran the headless bot with a CLI argument, ran the asynchronous HTTPS example, and confirmed invalid-certificate rejection.

Next phase: Phase 6 - runtime inspection, DAP, VS Code debugging, and language-server tooling.

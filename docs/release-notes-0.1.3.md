# Snake 0.1.3 Release Notes

Snake 0.1.3 ships Phases 7 through 12 and bumps every runtime/tool component
from 0.1.2 to 0.1.3.

## Shipped

- General awaitables: `task.await`, sleep, all/any, cancellation cleanup,
  supervision, timers, and a configurable bounded worker pool.
- HTTP CRUD/builders/retries/auth/URL encoding and callback WebSockets.
- SQLite, atomic KV and JSON-file state, and an in-memory TTL LRU cache.
- Discord REST/gateway foundations, mocks, routing, slash publication,
  per-guild configuration across all local stores, webhooks, and Ed25519
  interaction verification. Rich embeds/components, message updates, deferred
  responses, follow-ups, and a tested 15-command feature bot are included.
- TOML/JSON config, structured logs, shutdown/signal handlers, health, metrics,
  async tests, doc comments, and recursive dict/object conversion.
- Minimal HTTP/REST services, grouped/path routes, SSE, cron/interval jobs, and
  deterministic in-process events.
- Updated Snake IDE payload, VS Code highlighting/completion/snippets, offline
  docs, examples, portable package, and per-user setup wizard.

## Compatibility

0.1.1 and 0.1.2 source and project manifests remain accepted. The release adds
capabilities without changing existing syntax. `task.await_http` remains a
deprecated compatibility alias.

## Not Part Of 0.1.3

Redis, provider-specific OAuth helpers, secrets-manager providers beyond
environment variables, HTML templating, and operating-system process
supervision/deployment tooling remain deferred. Incremental unbounded SSE
remains experimental; Discord gateway and interaction behavior was verified in
a private test server.

See the Phase 7-12 completion reports for test matrices and limitations.

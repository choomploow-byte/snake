# Storage And Discord

## Storage

`sqlite.open(path)` returns a reference-counted SQLite connection.
`execute(sql, parameters)` and `query(sql, parameters)` require parameter lists;
query rows are insertion-ordered dictionaries. `start_execute` and
`start_query` return shared-pool awaitables. `:memory:` databases are supported.

`storage.kv_open(path)` stores small JSON-compatible values by key and replaces
its file atomically. `storage.json_file(path)` atomically loads/saves one
JSON-compatible value. These are configuration/state tools, not high-write
databases. `cache.create(max_entries, ttl_seconds)` creates a process-local TTL
LRU cache with no persistence.

All resources support explicit `close` where applicable and RAII cleanup.

## Discord

`discord.client(token)` provides event registration for message, reaction,
guild-member, and interaction events. `start()` begins gateway work while the
caller owns `task.run()`; `run()` is the single-purpose bot convenience.
Common REST paths are `send`, `reply`, `respond`, and `discord.webhook.send`.
Rate-limit responses are delayed/retried internally and sustained lockout uses
category `rate_limited`.

Gateway intents are inferred from the callbacks registered before `start()` or
`run()`. Slash interactions use only the standard guild intent. Message-content,
member, and presence-style features may require their corresponding privileged
intent to be enabled on the app's Bot page in the Discord Developer Portal.
`gateway_intents()` returns the inferred bitfield. Fatal Discord close codes,
including invalid tokens and disallowed intents, stop with a visible diagnostic.

`discord.command_router(prefix)` adds deterministic command dispatch.
`discord.guild_config(store)` provides per-guild keys over SQLite, KV, JSON-file,
or cache storage.
`discord.mock_client()` records sends/replies/responds and can emit events in
tests without a token.

Slash command descriptors can be queued with `register_slash_command`, inspected
in mocks, and published through the Discord REST API after a real gateway READY.
The real gateway path was not tested against a live bot account for this release.

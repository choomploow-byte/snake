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

`send`, `reply`, and `respond` accept either a plain string or a Discord message
dictionary. Rich dictionaries can contain `content`, `embeds`, `components`,
`allowed_mentions`, and other Discord message fields. `update` replaces the
source message after a component interaction, `defer` acknowledges work that
will take longer than Discord's response window, and `followup` sends another
message after an interaction. Mock-client records expose the normalized rich
dictionary as `record.payload` while retaining `record.text` for compatibility.

```snk
embed = dict()
embed.set(str("title"), str("Vote now"))
embed.set(str("description"), str("Choose an answer below."))

button = dict()
button.set(str("type"), int(2))
button.set(str("style"), int(3))
button.set(str("label"), str("Yes"))
button.set(str("custom_id"), str("vote:yes"))

row = dict()
row.set(str("type"), int(1))
row.set(str("components"), list(button))

response = dict()
response.set(str("embeds"), list(embed))
response.set(str("components"), list(row))
bot.respond(interaction, response)
```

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

The included `examples/discord_bot.snk` is a complete feature bot with 15 slash
commands, rich embeds, quick-action buttons, live polls, games, user/server
information, runtime statistics, and optional welcome messages. Set
`DISCORD_GUILD_ID` for immediate command publication while developing. Set
`DISCORD_WELCOME_CHANNEL_ID` to enable welcomes; this also requires the Server
Members Intent on the bot's Discord Developer Portal page.

Run its token-free offline integration check with:

```powershell
SNK run examples/discord_bot.snk --headless -- --self-test
```

The gateway and interaction response path have also been verified with a real
bot account in a private test server.

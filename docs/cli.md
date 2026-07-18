# Snake CLI Reference

```text
SNK run filename.snk
SNK check filename.snk
SNK test filename.snk
SNK build snake.project
SNK format filename.snk
SNK format filename.snk --check
SNK language-server
SNK debug-adapter
SNK documentation
SNK --update check
SNK --update newest
SNK --version
SNK --help
```

Compatibility aliases:

```text
SNK version
SNK help
```

`SNK documentation` opens the local offline documentation homepage. Set `SNAKE_DOCS_PATH` when testing a non-installed documentation path.

`SNK test` discovers top-level, zero-argument functions whose names begin with `test_`. It reports each pass or failure and exits non-zero if any test fails, which makes it suitable for CI.

`SNK language-server` and `SNK debug-adapter` are stdio protocol processes used
by editor integrations. They are not interactive shell commands. The official
VS Code extension starts and manages both processes.

`SNK run` accepts `--headless`, `--allow-headless-audio`, and script arguments
after `--`:

```console
SNK run bot.snk --headless -- "player one" "--verbose"
```

`SNK --update check` reads either:

- `SNAKE_UPDATE_URL`, which must be HTTPS
- `SNAKE_UPDATE_METADATA`, for local development testing
- `updater/latest-windows-x64.metadata` beside the installed files

`SNK --update newest` downloads only HTTPS installer URLs and verifies SHA-256 before launching the installer.

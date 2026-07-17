# Snake CLI Reference

```text
SNK run filename.snk
SNK check filename.snk
SNK format filename.snk
SNK format filename.snk --check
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

`SNK --update check` reads either:

- `SNAKE_UPDATE_URL`, which must be HTTPS
- `SNAKE_UPDATE_METADATA`, for local development testing
- `updater/latest-windows-x64.metadata` beside the installed files

`SNK --update newest` downloads only HTTPS installer URLs and verifies SHA-256 before launching the installer.

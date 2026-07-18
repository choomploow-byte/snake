# Snake Update Metadata

Snake update checks use a small line-based metadata format so the updater can validate releases without a JSON dependency.

Example:

```text
format=snake-release-v1
version=0.1.3
platform=Windows
architecture=x64
installer_url=https://example.com/Snake-Setup-0.1.3-Windows-x64.exe
installer_sha256=0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef
vsix_url=https://example.com/Snake-Language-Support-0.1.3.vsix
vsix_sha256=0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef
release_notes_url=https://example.com/releases/0.1.3.html
```

Rules:

- `format` must be `snake-release-v1`.
- `version` must be semantic versioning: `MAJOR.MINOR.PATCH`.
- Installer and VS Code extension URLs must use HTTPS.
- Downloads are rejected when their SHA-256 hash does not match the metadata.
- Snake source code and user projects are never uploaded during update checks.

Installed Windows builds check this GitHub metadata URL by default:

```text
https://github.com/choomploow-byte/snake/releases/latest/download/latest-windows-x64.metadata
```

The latest-release asset keeps update checks independent of the repository's
source-branch merge timing.

Developer builds may set `SNAKE_UPDATE_METADATA` to a local metadata file or `SNAKE_UPDATE_URL` to an HTTPS metadata URL for testing. Set `SNAKE_NO_UPDATE_CHECK=1` to silence automatic notices during local runs.

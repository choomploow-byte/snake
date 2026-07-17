# Snake Formatter

The official formatter is implemented in C++ in `src/formatter` and is exposed through:

```text
SNK format filename.snk
SNK format filename.snk --check
```

It currently normalizes:

- Four-space indentation
- Mixed tabs/spaces in leading indentation
- Spacing around operators
- Spacing after commas
- Block indentation after `then:` and `else:`
- Comments beginning with `~~`

The formatter preserves string contents, including `~~` inside strings.

The VS Code extension delegates formatting to `SNK format` so editor formatting and CLI formatting stay consistent.

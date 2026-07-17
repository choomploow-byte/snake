# Snake Errors

Snake reports syntax, type, name, runtime, and internal errors with source locations.

Example:

```text
Snake Type Error in game.snk at line 2, column 1

    score = str("ten")
    ^

'score' was defined as int, but this value is str.
```

Invalid programs return a non-zero process exit code. Raw C++ exception text is only shown as an internal error boundary if Snake itself fails unexpectedly.

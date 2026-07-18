# Error Handling

Snake distinguishes catchable operational failures from programming and interpreter errors.

```snake
message = str("")
try then:
    file.read(str("save.txt"))
catch err then:
    message = err.message
```

`err` is lexical to the catch block and exposes:

```text
err.message   str
err.category  str
err.file      str
err.line      int
err.column    int
```

## Catchability

Catchable categories are:

- `file_io`: file read/write/append/delete failures.
- `explicit_failure`: `fail(str("message"))`.
- `network`: reserved for the Phase 5 networking implementation.
- `json`: reserved for the Phase 5 JSON implementation.

Syntax, name, and type errors detected by `SNK check` never execute and cannot be caught. Ordinary runtime programming errors such as division by zero, assertion failures, interruptions, and internal errors also halt rather than entering `catch`.

An uncaught operational failure uses the same full source diagnostic and non-zero exit behavior as other Snake errors. An error raised by a catch body propagates normally.

Cooperative task errors are raised by the `task.poll()` or `task.run()` call that executes the failing task statement, so a surrounding `try/catch` may handle catchable categories normally. Cancelling a task does not raise an error. Asynchronous HTTP errors are raised when `net.http.result()` consumes the completed handle.

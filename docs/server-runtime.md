# Servers, Operations, And Automation

## HTTP Server

```snake
fn health_route(request: native) -> native then:
    return http_server.json_response(int(200), health.status())

server = http_server.create()
server.route(str("GET"), str("/health"), health_route)
server.listen(int(8080))
task.run()
```

Routes accept GET, POST, PUT, PATCH, and DELETE method strings. A path such as
`/users/:id` exposes `request.param(str("id"))`; `request.json()` decodes the
body; and `server.group(str("/api"))` creates a prefixed route group. Requests
also expose `method`, `path`, `headers`, and `body`.

Responses are created with `text_response`, `json_response`, or
`stream_response`. The equivalent fluent SSE form is:

```snake
response = http_server.response()
response.start_stream(int(200))
response.write_event(str("ready"), data)
return response
```

The server binds to `127.0.0.1` by default. Pass an explicit IPv4 host as the
second `listen` argument when remote access is intentional. Native reads use the
shared bounded worker pool; Snake route callbacks remain single-threaded.

`discord.verify_interaction(request, public_key)` verifies the Discord
`X-Signature-Ed25519` signature over timestamp plus exact request body using
Monocypher Ed25519. Missing or invalid signatures return `false`; malformed key
material raises a normal type diagnostic.

## Operations

`config.load(path, fallback=...)` reads TOML or JSON. TOML settings can use an
explicit inline table such as `{ value = 8080, env_override = "PORT" }`.
Structured logs support `debug`, `info`, `warn`, and `error`, plus plain or JSON
Lines output. `runtime.on_shutdown` handlers run in registration order;
`runtime.shutdown()` requests graceful shutdown. Prefer this over raw
`process.on_signal` callbacks.

`health.set_check(name, function)` registers a boolean check and
`health.status()` returns a dictionary. `metrics.increment`, `metrics.gauge`,
and `metrics.snapshot` provide process-local observability. `process.pid()` and
`process.uptime()` provide introspection.

## Events And Scheduling

`events.on(name, function)` preserves registration order.
`events.emit(name, payload)` invokes handlers synchronously on the interpreter
loop and returns the number invoked.

`scheduler.every(seconds, function)` returns an integer cancellation handle.
`scheduler.cron(expression, function)` accepts five local-time fields: minute,
hour, day of month, month, and weekday. Each field supports only `*`, an exact
integer, or `*/n`. Unsupported syntax raises category `validation` rather than
being partially interpreted. `scheduler.cancel(handle)` and `scheduler.clear()`
stop jobs.

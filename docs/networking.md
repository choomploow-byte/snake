# Networking

Snake networking uses Windows WinHTTP with operating-system proxy behavior and
certificate validation enabled. APIs do not expose a switch to disable TLS
verification.

## HTTP Client

```snake
request = net.http.request(str("POST"), str("https://api.example.com/messages"))
request.bearer_auth(token)
request.json_body(payload)
request.timeout(int(5000))
request.retry(int(3), float(0.5), allow_unsafe=bool(true))
response = task.await(request.send())
```

Builders support `header`, `query`, `json_body`, `form_body`, `timeout`,
`retry`, `basic_auth`, and `bearer_auth`. Responses expose `status`, `headers`,
`body`, `ok()`, `json()`, and `events()`. The default timeout is 10 seconds and
response bodies are capped at 8 MiB. GET, PUT, and DELETE may retry by default;
POST and PATCH require `allow_unsafe=true` because replay can duplicate effects.

Convenience awaitables are `start_get`, `start_post`, `start_put`,
`start_patch`, and `start_delete`. `net.url.build` percent-encodes path and query
components. `net.http.mock(pattern, response)` is accepted only during
`SNK test`.

`net.http.start_get_stream` returns the same awaitable and `response.events()`
parses bounded server-sent-event payloads into dictionaries with `name` and
`data`. Version 0.1.3 buffers the bounded response before exposing events; it
does not provide an unbounded, permanently open SSE iterator.

## WebSockets

```snake
socket = task.await(net.websocket.start_connect(url, int(10000)))
socket.on_message(show_message)
socket.on_close(show_close)
socket.set_max_payload(int(1048576))
socket.set_heartbeat(float(30.0))
socket.send_text(str("hello"))
```

Callbacks fire only while Snake pumps its event loop, never from a native worker
thread. Text and binary messages are distinct; received messages expose `text`
and `bytes`. `start_receive()` also returns an awaitable. `close(code, reason)`
performs a graceful close.

WinHTTP handles incoming protocol ping/pong internally and does not expose a
client ping-frame send API. Snake's heartbeat setting therefore enforces a
liveness/grace timer and closes an inactive socket; it does not claim to emit a
raw ping frame. The optional `on_pong` callback is reserved for transports that
can expose pong delivery and is not fired by the WinHTTP backend.

HTTP integration tests cover a real local server, timeout, large payload,
interrupted response, CRUD methods, and concurrent requests. HTTPS certificate
validation uses the Windows default and was not tested against a dedicated
invalid-certificate fixture in this release.

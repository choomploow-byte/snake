# Networking

Snake networking uses Windows WinHTTP with normal operating-system proxy behavior and certificate validation. TLS verification is never disabled by the API.

## HTTP

```snake
headers = dict()
headers.set(str("accept"), str("application/json"))

response = net.http.get(str("https://example.com/data"), headers, int(10000))
console.print(response.status)
console.print(response.body)
console.print(response.headers.get(str("content-type")))
```

`net.http.get(url, headers=dict(), timeout_ms=10000)` and `net.http.post(url, body, headers=dict(), timeout_ms=10000)` return an object with `status`, `headers`, and `body`. Header names are normalized to lowercase. Response bodies are capped at 8 MiB. Timeouts are from 1 through 300,000 milliseconds.

Asynchronous HTTP uses a lazy fixed pool of four workers, a maximum pending queue of 128, and at most 1,024 retained handles. It never creates one thread per request:

```snake
request = net.http.start_get(url, dict(), int(10000))
task.await_http(request)
response = net.http.result(request)
```

The corresponding functions are `start_get`, `start_post`, `is_done`, `result`, and `cancel`. `result` consumes its handle. Cancellation prevents delivery of a result; a request already inside WinHTTP finishes or reaches its timeout before its native resources are released. Direct IOCP integration is not claimed in this release; WinHTTP owns the transport, while Snake bounds submission and worker concurrency.

## WebSockets

The API is `net.websocket.connect`, `is_open`, `send_text`, `send_binary`, `receive`, and `close`. A received message is an object with `kind` (`text`, `binary`, or `close`), `text`, and `data`. Binary data is a list of integer bytes. Messages default to a 1 MiB cap; callers may pass a receive cap up to 16 MiB. WinHTTP handles protocol ping/pong frames internally. `close` performs the WebSocket close handshake and native handles are released at shutdown.

WebSocket receive is synchronous in this version and is therefore rejected inside cooperative tasks. HTTP and WebSocket failures are catchable `network` errors.

## Benchmarking

Run:

```powershell
powershell -ExecutionPolicy Bypass -File tools\benchmark-network.ps1 -Requests 100 -Concurrency 8
```

The harness reports Snake version, Release mode, Windows and CPU, request count, concurrency, throughput, p50/p95/p99 wall latency, peak process memory, total CPU time, and the procedure. It includes interpreter process startup and is a repeatable end-to-end CLI benchmark, not a claim about in-process server capacity.

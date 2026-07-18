# Tasks And Awaitables

Snake 0.1.3 uses one event loop and one native worker pool for asynchronous work.
HTTP requests, WebSocket connects/receives, SQLite operations, and timers return
native awaitables accepted by `task.await`.

```snake
fn download() -> void then:
    request = net.http.start_get(str("https://example.com"), dict(), int(10000))
    response = task.await(request)
    console.print(response.status)

task.start(download)
task.run()
```

`task.await` is valid only in a function reached exclusively through
`task.start` or `task.supervise`; `SNK check` rejects a top-level path to an
awaiting function. `task.await_http` remains as a deprecated compatibility alias
and keeps its old no-result behavior.

`task.await_all(list(...))` returns results in input order. `task.await_any`
returns the first completed result. Operations are submitted before the wait and
run concurrently on the bounded native pool. The pool defaults to four workers,
accepts at most 128 queued operations, and can be configured from 1 through 32
workers with `SNAKE_WORKER_THREADS`.

## Sleeping And Blocking

`task.sleep(seconds)` suspends the current task while sibling tasks, sockets,
servers, schedulers, and callbacks continue through the same loop. Use it inside
tasks. `time.wait(seconds)` blocks the interpreter thread and should not be used
in server or bot loops. Legacy direct-statement `task.wait` and `task.yield`
remain supported.

## Cancellation And Supervision

`task.cancel(handle)` cancels a task or native awaitable. A task's
`task.on_cancel(function)` handlers run in registration order before teardown.
`task.supervise(function, max_restarts, backoff_seconds)` restarts a failed
zero-argument `void` task with exponential backoff and surfaces the final error
after the restart budget is exhausted.

Task scalar environments are snapshots. Lists, dictionaries, objects, and
native resources retain shared identity, so use a shared reference value when
tasks need to exchange mutable state.

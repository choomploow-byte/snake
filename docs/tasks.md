# Cooperative Tasks

Snake tasks are single-threaded, cooperative executions of an existing zero-argument `void` function. Starting a task does not move arbitrary Snake code onto an operating-system thread.

```snake
fn countdown() -> void then:
    console.print(str("waiting"))
    task.wait(float(1.0))
    console.print(str("done"))

handle = task.start(countdown)
task.run()
assert(task.is_done(handle))
```

`task.start(function)` returns an integer handle. `task.poll()` runs ready work without sleeping and returns whether unfinished tasks remain. `task.run()` drains all tasks, sleeping until the next timer or asynchronous HTTP completion. `task.cancel(handle)` cancels future execution, `task.is_done(handle)` observes completion, and `task.yield()` moves to the next ready task.

`task.wait(seconds)`, `task.yield()`, and `task.await_http(handle)` must be direct statements in the task function body. This stackless restriction makes resume locations explicit and stable. Task functions do not return results; use native resources such as an HTTP handle or mutate a shared list, object, or dictionary when communication is needed.

Each task receives a snapshot of visible scalar bindings when started. Reference values in that snapshot retain shared identity. Since only one task executes Snake code at a time, shared mutation has deterministic cooperative ordering and no Snake-level data race. Errors are observed and propagated by the `task.poll()` or `task.run()` call that executes the failing statement. Cancellation marks a task complete; interpreter shutdown cancels all remaining work.

Blocking `time.wait`, `console.input`, synchronous HTTP, WebSocket connect, and WebSocket receive are rejected inside tasks. Use `task.wait` and asynchronous HTTP instead. Rendering remains on the interpreter thread; a game loop should call `task.poll()` once per frame.

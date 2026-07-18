# Snake Language Specification 0.1.3

Snake source files are UTF-8 text files ending in `.snk`. Programs run with `SNK run file.snk` and need no imports. Line comments begin with `~~`; `#` is not a comment marker. Blocks are indentation based and use four spaces.

## Values And Bindings

A variable receives a fixed type from its first assignment. A later value must have exactly that type. Direct declarations conventionally use constructors:

```snake
active = bool(true)
score = int(10)
speed = float(4.5)
name = str("Snake")
items = list()
lookup = dict()
player = object()
```

`list(value, ...)` creates a list from its arguments. Passing one existing list to `list(...)` preserves that list reference for backward compatibility.

A constant binding cannot be reassigned:

```snake
const GRAVITY = float(9.8)
```

The object referenced by a constant binding is not recursively frozen; `const` protects the binding itself.

## Operators

Precedence from highest to lowest is:

```text
call/member        f(x), player.hp
unary              -x, not x
factor             *, /, %
term               +, -
string join        ++
range              t
comparison         <, <=, >, >=
equality           ==, !=
and                and
or                 or
```

Binary operators at one level associate from left to right. `/` returns `float`; `%` requires `int`; both report zero divisors. `t` creates an inclusive integer range.

`++` joins standard display representations and always returns `str`:

```snake
message = "Score: " ++ score
```

`combine(value)` remains available and converts its result to `str`, so older `combine("Score: " ++ score)` programs continue to work. Numeric addition uses `+`, never `++`.

Compound assignment supports `+=`, `-=`, `*=`, `/=`, and `%=`. It evaluates a writable target once, applies the corresponding arithmetic operator, and requires the result to retain the target's fixed type. Consequently, `/=` is valid for a `float` target but an `int /= int` assignment is rejected because `/` produces `float`.

## Objects

`object()` creates an empty reference object. A property receives a fixed type when first assigned:

```snake
player = object()
player.name = str("Nova")
player.hp = int(100)
player.position = object()
player.position.x = float(10.0)
player.hp -= int(25)
```

Unknown reads and property type changes are errors, with close-name suggestions when available. Objects can be nested, placed in lists, passed to functions, and returned from functions. Assignment and function passing preserve object identity. Cyclic object graphs are rejected during checking when their shape is known and again at runtime as a safety boundary.

Object literals such as `{"name": str("Nova")}` remain supported. List indexing and user-defined object methods are not part of Phase 1.

## Loops

The official collection loop is `for item in collection then:`. It accepts lists and inclusive integer ranges:

```snake
for score in scores then:
    total += score

for number in 1 t 10 then:
    console.print(number)
```

`break`, `continue`, and nested loops are supported. The loop variable is lexical and is unavailable after the loop. List iteration uses a snapshot of the list's elements at loop entry, so later mutation does not change that active iteration.

## Functions

Parameters and return values have explicit types. Use `void` when no value is returned:

```snake
fn add(left: int, right: int) -> int then:
    return left + right
```

Objects and lists are passed and returned by reference. Scalar values and strings use value semantics. Function literals and closure capture are not yet supported.

## Enums

Enums define a closed set of checked values:

```snake
enum Direction then:
    Up
    Down
    Left
    Right

facing = Direction.Up
```

Unknown members fail during `SNK check`. Enum values support `==` and `!=`, display as `EnumName.Member`, and are truthy in conditions. Ordered enum comparison is not supported.

## Native Tests

`assert(condition)` and `assert.raises(function_name)` are available in any Snake file. `SNK test file.snk` discovers zero-argument functions beginning with `test_`:

```snake
fn test_add() -> void then:
    assert(int(2) + int(3) == int(5))
```

Each test runs in the same interpreter after top-level setup. A failed test receives a full diagnostic; any failure produces a non-zero exit code. `assert.raises` currently accepts a named zero-argument function because anonymous function literals are not yet part of Snake.

See `memory-model.md` for ownership, identity, mutation, and resource-lifetime rules.

## Typed Input Validation

`console.input` accepts an `lf(...)` contract with an optional inclusive numeric range, named validator function, and lazy `fallback=` expression:

```snake
level = console.input(
    "Level: ",
    lf(int, 1 t 100, valid_level, fallback = int(1))
)
```

The order is conversion, range, validator, result. Invalid input retries unless a fallback exists. See `input-validation.md` for the complete grammar and static rules.

## Error Handling

`try` handles catchable file I/O, JSON, networking, and explicit `fail(...)`
operations:

```snake
try then:
    file.read(str("save.txt"))
catch err then:
    console.print(err.category ++ ": " ++ err.message)
```

Programming errors remain uncatchable. See `error-handling.md` for categories
and error fields. Structured schema syntax is designed in `schema-design.md`, but schema
validation remains inactive in 0.1.3 even though dictionaries and JSON are now
implemented.

## Dictionaries And Tuples

`dict()` creates a mutable, insertion-ordered collection with `str` keys. Its
methods are `set`, `get`, `contains`, `remove`, `keys`, and `values`. Existing-key
updates retain insertion position; keys and values return list snapshots.

`tuple(...)` creates an immutable heterogeneous return group. Tuples are used for
function returns and atomic destructuring:

```snake
fn bounds() -> tuple then:
    return tuple(int(1), int(10))

low, high = bounds()
```

The checker validates tuple arity before execution. Ordinary tuple variables,
tuple parameters, and storing tuples in collections are intentionally unsupported.

## Projects And Builds

A `snake.project` manifest declares the entry file, a deterministic source glob,
an asset root, build hints, and required Snake version. Non-entry files may
declare functions and enums; executable top-level statements belong to the entry
file. The checker merges declarations while preserving original source paths.

```console
SNK check snake.project
SNK run snake.project
SNK test snake.project
SNK build snake.project
```

`SNK build` produces a portable directory containing `SNK.exe`, the selected
sources, assets, manifest, and `run.cmd`. See `project-format.md`.

## JSON

`json.parse(text)` maps JSON objects to dictionaries, arrays to lists, and null
to `none`. `json.stringify(value, pretty=false)` accepts JSON-compatible values.
The codec validates UTF-8 and Unicode escapes and enforces document, string,
nesting, and item limits. Failures are catchable `json` errors.

## Cooperative Tasks

Tasks are deterministic, stackless executions of zero-argument `void` functions
on the interpreter thread. Scalar bindings are snapshotted at start and reference
values preserve shared identity. `task.wait`, `task.yield`, and
`task.await_http` suspend only when used as direct statements. `task.poll` runs
ready work and `task.run` drains the scheduler.

## Networking

`net.http` provides native GET/POST, response headers/status/body, TLS
validation, redirects, decompression, timeouts, payload limits, and bounded
asynchronous handles. `net.websocket` provides connect, text/binary send,
receive, state, and graceful close. Network failures are catchable. WebSocket
receive remains available for compatibility; task code should use the 0.1.3
awaitable WebSocket receive and callback APIs.

## Headless Programs And Process Access

`SNK run file.snk --headless -- arguments` disables visual APIs and passes values
to `args`. `env` exposes read-only process environment lookup. Headless audio is
disabled unless `--allow-headless-audio` is present. Visual/audio violations are
rejected during checking where possible and again at runtime.

## Developer Tooling

`SNK language-server` is a Content-Length framed stdio LSP with diagnostics,
hover, same-document definition lookup, and built-in completion. `SNK
debug-adapter` is a stdio DAP with launch, breakpoints, pause/continue, stepping,
call stacks, locals/globals, nested value inspection, runtime errors, and clean
termination. The official VS Code extension wires these services to `.snk`
highlighting, formatting, snippets, commands, and F5 launch profiles.

Current debugger limits are conditional/data breakpoints, expression evaluation,
paused-variable mutation, and separate cooperative-task threads. See
`debugging.md` and `vscode.md`.

# Snake Memory Model

This document defines the Phase 1 ownership model. It deliberately distinguishes implemented behavior from later runtime work.

## Value And Reference Semantics

- `bool`, `int`, `float`, ranges, and enum values use value semantics. Assignment and argument passing copy the value.
- `str` is immutable from Snake code and currently uses copied C++ string storage. Assignment cannot make one string mutate another.
- Lists and objects are reference-counted heap values. Assignment, function arguments, and return values preserve identity instead of deep-copying contents.
- List and object equality is identity equality. Two separately created containers are different even if their displayed contents match.
- `list(existing_list)` preserves the existing reference. `list(value, ...)` creates a new list.
- Object property mutation is visible through every reference to that object. A property keeps the type established by its first assignment.
- List mutation APIs are not part of Phase 1. `for` takes an element snapshot before iteration, defining stable behavior for the mutation APIs planned later.

## Cycles

Snake Phase 1 chooses the policy of disallowing cyclic object graphs. Assigning an object, or a list containing an object, into a property is rejected if that reference would lead back to the target object. The semantic analyzer rejects statically known shape cycles and the runtime repeats the identity-based check for dynamic cases.

This rule prevents reference-counted object/list cycles from becoming permanently retained. Self-references and indirect cycles are both invalid.

## Functions And Closures

Named functions are program-owned declarations rather than independently allocated closure objects. A named function can be passed to `assert.raises`, but anonymous functions and lexical closure capture are not implemented. Therefore Phase 1 has no closure-capture lifetime to retain or collect.

## Native Resources

Native rendering state owns its Win32, GDI, Direct3D, and image resources. Explicit `render2d.close()` and `render3d.close()` release active renderer state; process shutdown also destroys runtime-owned native state. C++ ownership wrappers are used where the current renderer supports them.

Dictionaries are reference-counted mutable values with insertion-ordered storage. Assignment and function arguments share dictionary identity, as they do for lists and objects. Dictionary keys are owned immutable strings. The runtime rejects direct or nested dictionary self-cycles. Tuples own a fixed vector of values and expose no mutation API; they exist only long enough to cross a return/destructuring boundary.

Task state is owned by its interpreter and cancelled at interpreter shutdown. Task scalar environments are snapshots; reference containers preserve shared identity and execute on one interpreter thread. HTTP, WebSocket, SQLite, and timer awaitables share a bounded worker pool. WinHTTP, Winsock server, WebSocket, SQLite, KV/JSON-file, cache, Discord client, request, response, and awaitable values are reference-counted native resources with explicit close where appropriate and RAII cleanup at release/shutdown.

## Shutdown And Stress Coverage

Interpreter scopes release their references when blocks, function calls, loops, and the interpreter end. Automated tests repeatedly create temporary strings, lists, objects, SQLite connections, caches, servers, requests, and sockets. Graphics smoke tests exercise renderer startup and shutdown separately; networking tests include concurrent and interrupted local connections.

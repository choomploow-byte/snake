# Structured Schema Design

Status: designed in Phase 2; parser/runtime activation is intentionally deferred until dictionaries and JSON exist. This document is a contract for that implementation, not a claim that `schema` works today.

## Proposed Syntax

```snake
schema Message unknown reject then:
    id: int
    display_name: str length 1 t 64
    confidence?: float range 0.0 t 1.0
    tags: list(str)
    profile: object unknown reject then:
        active: bool
        level: int range 1 t 100
```

Rules:

- A field is required by default; `?` makes it optional.
- Primitive field types are `str`, `int`, `float`, and `bool`.
- `list(type)` validates every element recursively.
- `object ... then:` introduces a nested shape.
- `range start t end` applies inclusive numeric bounds and must match the numeric field type.
- `length minimum t maximum` applies inclusive Unicode code-point limits to `str`.
- `unknown reject` is the default and reports properties not declared by the schema.
- `unknown allow` preserves additional properties after validating declared ones.
- Duplicate fields, reversed bounds, incompatible constraints, and unknown schema references are static errors.

## Runtime Contract

JSON objects will use Snake's insertion-ordered `dict` type planned in Phase 4; schema validation will not introduce a second map representation. `json.parse` must first parse safely, then validate the resulting values. A future validated form will be documented only after both features exist, expected to resemble:

```snake
message = json.parse(payload, lf(dict, Message))
```

Validation diagnostics must include the JSON path, schema field source, payload position when available, and the ordinary Snake source location of the call. Limits for document size, nesting, list length, and string length are mandatory before activation.

Schema declarations are project-visible definitions, participate in duplicate-name checking, and cannot depend on source discovery order. Recursive schemas are rejected in the first implementation unless a bounded recursion model is designed and tested.

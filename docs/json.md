# JSON

`json.parse(text)` parses UTF-8 JSON into Snake values. JSON objects use the same insertion-ordered `dict` type exposed to programs; arrays use `list`, and `null` maps to `none`. Duplicate object properties, malformed escapes, invalid surrogate pairs, invalid UTF-8, non-finite numbers, and trailing data are rejected with a catchable JSON error and byte position.

```snake
data = json.parse(str("{\"name\":\"Snake\",\"scores\":[10,20]}"))
console.print(data.get(str("name")))
text = json.stringify(data, true)
```

`json.stringify(value, pretty=false)` supports `none`, `bool`, `int`, finite `float`, `str`, `list`, and `dict`. It rejects unsupported resources and cyclic containers.

Default limits are 8 MiB per document, 128 nesting levels, 1 MiB per decoded string, and 100,000 items per container. The limits are runtime constants in this release. Schema declaration syntax remains a documented future extension; 0.1.3 does not claim executable named schemas.

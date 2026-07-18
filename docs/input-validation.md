# Typed Input And `lf(...)`

`lf` means "looking for". It describes conversion and validation for `console.input`.

## Grammar

```text
lf-expression = "lf" "(" type ["," range] ["," validator] ["," fallback] ")"
type          = "str" | "int" | "float" | "bool"
range         = expression "t" expression
validator     = function-name
fallback      = "fallback" "=" expression
```

The range and validator are optional positional arguments in that order. `fallback=` is optional and must be last. Whitespace around `=` is insignificant. Duplicate range, validator, or fallback arguments are errors.

Supported forms include:

```snake
lf(int)
lf(int, 1 t 10)
lf(str, check_username)
lf(int, fallback = int(0))
lf(int, 1 t 100, valid_level, fallback = int(1))
```

An `int` range requires two `int` endpoints. A `float` range requires two `float` endpoints. Other requested types cannot have numeric ranges. A constant range whose start is above its end fails during `SNK check`; dynamic bounds receive the same check at runtime.

## Validators

A validator is a named function with exactly one parameter of the requested type and a `bool` return type:

```snake
fn check_username(username: str) -> bool then:
    return str.len(username) > int(3)

name = console.input("Username: ", lf(str, check_username))
```

Validator signature mismatches fail during `SNK check`. A runtime error raised inside a validator is propagated with its Snake source diagnostic; it is not converted into ordinary input rejection.

## Evaluation

For each entered line Snake:

1. Converts the text to the requested type.
2. Checks the inclusive range when present.
3. Calls the validator with the converted value when present.
4. Returns the converted value when every check succeeds.
5. Evaluates and returns `fallback=` when a check fails and a fallback exists; otherwise it explains the expectation and prompts again.

The fallback expression is evaluated only after conversion or validation fails. It must produce exactly the requested type. It does not hide input-stream failures, validator errors, type errors, or internal runtime errors.

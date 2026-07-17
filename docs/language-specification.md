# Snake Language Specification 0.1

Snake source files are UTF-8 text files ending in `.snk`. Programs run with `SNK run file.snk` and need no imports.

## Values

Variables receive their type from the first value assigned to them. Reassigning a different type is a type error.

Default constructors:

```snake
bool()
str()
int()
float()
list()
object()
```

Direct declarations should use explicit constructors:

```snake
score = int(10)
name = str("Snake")
active = bool(true)
```

Numeric literals may be used inside expressions:

```snake
next = score + 1
```

## Comments And Blocks

Line comments begin with `~~`. Blocks are indentation based and should use four spaces. Tabs and spaces cannot be mixed in one indentation prefix.

## Functions

Snake 0.1 uses one official function syntax:

```snake
fn add(left: int, right: int) -> int then:
    return left + right
```

Parameter types and return types are explicit. Use `void` for functions that do not return a value.

## Operators

Precedence from highest to lowest:

```text
call/member        f(x), console.print
unary              -x, not x
factor             *, /, %
term               +, -
combine join       ++
range              t
comparison         <, <=, >, >=
equality           ==, !=
and                and
or                 or
```

`/` returns a float and reports division by zero. `%` works on ints. `t` creates an inclusive integer range for built-ins such as `cpu.random.number(1 t 10)`. `++` is only valid inside `combine()`.

## Lists And Objects

Snake 0.1 supports literals:

```snake
numbers = [int(1), int(2), int(3)]
player = {"name": "Alex", "score": int(10)}
```

Indexing and user-defined object methods are not part of 0.1.

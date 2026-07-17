# Snake Syntax 0.1

```snake
console.print("hello")

score = int(5)
score = score + 1

if score >= 10 then:
    console.print("high")
else if score > 0 then:
    console.print("positive")
else:
    console.print("zero")

while score > 0 then:
    score = score - 1
    if score == 2 then:
        continue
    if score == 1 then:
        break

fn square(value: int) -> int then:
    return value * value

console.print(square(int(4)))
```

`console.input(prompt, lf(type))` accepts `lf(str)`, `lf(int)`, `lf(float)`, and `lf(bool)`.

```snake
name = console.input("Whats your name", lf(str))
age = console.input("Whats your age", lf(int))
console.print(combine("Hello " ++ name ++ ", age " ++ age))
```

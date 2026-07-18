# Snake Syntax 0.1

```snake
~~ Comments begin with two tildes.
enum Difficulty then:
    Easy
    Normal
    Hard

const GAME_NAME = str("Snake")

player = object()
player.name = str("Nova")
player.hp = int(100)
player.hp -= int(25)

scores = list(int(10), int(20), int(30))
total = int()
for score in scores then:
    total += score

if total >= int(50) then:
    console.print(player.name ++ " scored " ++ total)
else:
    console.print("Keep going")

while player.hp > int(0) then:
    player.hp -= int(1)
    if player.hp == int(2) then:
        continue
    if player.hp == int(1) then:
        break

fn square(value: int) -> int then:
    return value * value
```

Typed console input accepts `lf(str)`, `lf(int)`, `lf(float)`, and `lf(bool)`:

```snake
name = console.input("Whats your name", lf(str))
age = console.input("Whats your age", lf(int))
console.print("Hello " ++ name ++ ", age " ++ age)
```

Range, validator, and lazy fallback forms can be combined:

```snake
fn valid_age(age: int) -> bool then:
    return age != int(13)

age = console.input(
    "Age: ",
    lf(int, 1 t 120, valid_age, fallback = int(1))
)
```

Catch operational errors with `try`/`catch`; raise one explicitly with `fail(...)`:

```snake
try then:
    file.read(str("save.txt"))
catch err then:
    console.print(err.message)
```

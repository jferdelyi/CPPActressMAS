# 19 · rumour: agents tied by who knows whom

Agents need no place. Here, what ties them is who knows whom: a rumour goes from friend to friend. Each person shows
whether it believes the rumour, and looks at its own friends only. It believes once enough of them do; at the next turn,
it tells them all.

| Person | Friends | Believes when |
|---|---|---|
| ana | bob, cleo | from the start |
| bob | ana, cleo, dan | one friend does |
| cleo | ana, bob, eve | two friends do |
| dan | bob, eve | one friend does |
| eve | cleo, dan, finn | two friends do |
| finn | eve | two friends do: never, with only one |

## Run it

``` bash
cmake --preset debug
cmake --build --preset debug --target Rumour
build/debug/Examples/Rumour
```

## What you see

```
turn 1: ana tells 2 friends
turn 1: cleo hears it from ana, 1 of 3 friends believe it: not sure
turn 1: bob hears it from ana, 1 of 3 friends believe it: true!
turn 2: bob tells 3 friends
turn 2: dan hears it from bob, 1 of 2 friends believe it: true!
turn 3: cleo hears it from bob, 2 of 3 friends believe it: true!
turn 3: dan tells 2 friends
turn 3: eve hears it from dan, 2 of 3 friends believe it: true!
turn 4: cleo tells 3 friends
turn 4: eve tells 3 friends
turn 4: finn hears it from eve, 1 of 1 friends believe it: not sure
ana believes it
cleo believes it
bob believes it
dan believes it
eve believes it
finn does not
```

cleo doubts at first, and changes its mind once bob believes too.

## What it uses

| Function | Header | Role here |
|---|---|---|
| `look<Opinion>(id)` | `CPPActressMAS/Agent.h` | What one friend shows, without going through the others |
| `show(view)` | `CPPActressMAS/Agent.h` | Whether it believes the rumour |
| `send(ids, content)` | `CPPActressMAS/Agent.h` | The same message to each friend |
| `after(turns, then)` | `CPPActressMAS/Agent.h` | Tells them at the next turn; nothing holds the agent back until then |
| `agent_by_name(name)` | `CPPActressMAS/Agent.h` | Turns the names of the friends into ids, once |
| `Environment::look<Opinion>()` | `CPPActressMAS/Environment.h` | The program reads them all at the end |

An agent that shows twice in a turn is seen once, with what it showed last. For something that must not be missed, send
a message.

Its test, `examples.Rumour.approval`, compares its output with
[`tests/examples/expected/Rumour.txt`](../tests/examples/expected/Rumour.txt).

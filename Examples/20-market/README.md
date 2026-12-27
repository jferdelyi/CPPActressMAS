# 20 · market: a value that everyone changes

A market has a board, that every agent reads and changes: a price, how many would buy at that price, how many would sell.
At each turn, whoever agrees with the price adds one to the board. They all do it at the same time, from several threads.
Between two turns, the market moves the price: up when there are more buyers, down when there are more sellers. Once there
are as many of each, it closes.

Then a clerk asks each buyer whether it bought, and compares with the board: no change was lost.

## Run it

``` bash
cmake --preset debug
cmake --build --preset debug --target Market
build/debug/Examples/Market
```

## What you see

```
price 8: 13 buy, 5 sell
price 9: 12 buy, 6 sell
price 10: 11 buy, 7 sell
price 11: 10 buy, 8 sell
price 12: 9 buy, 9 sell
the board says 9 buyers; 9 of 20 say they bought
```

## What it uses

| Function | Header | Role here |
|---|---|---|
| `Environment::share(value)` | `CPPActressMAS/Environment.h` | Puts the board in the environment: any type of the program, one value of each type |
| `shared<Board>()` | `CPPActressMAS/Agent.h` | Reads the board, as it was when the turn began |
| `change<Board>(function)` | `CPPActressMAS/Agent.h` | Changes it: the changes of a turn add up, without a lock to write |
| `Environment::turn_finished(turn)` | `CPPActressMAS/Environment.h` | The market moves the price while no agent runs |
| `ask(ids, content, turns, then)` | `CPPActressMAS/Agent.h` | One question to every buyer; `then` receives the replies together |
| `Environment::stop()` | `CPPActressMAS/Environment.h` | Ends the simulation once the clerk has its answer |

**Which one to use?** `share` for what belongs to everyone, `show` for what one agent says of itself
([05-observables](../05-observables/README.md)), a message for what someone must receive.

Its test, `examples.Market.approval`, compares its output with
[`tests/examples/expected/Market.txt`](../tests/examples/expected/Market.txt).

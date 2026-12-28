# Integration tests

Several environments together, without any network. The top of each file says what it checks.

``` bash
ctest --preset debug-integration
```

| Test | What it checks |
|---|---|
| `integration.loopback` | environments that write to each other, with every codec, and messages lost or repeated on purpose |
| `integration.transparent_loopback` | environments of one process that meet without any setting |
| `integration.migration` | an agent that moves: nothing is lost, nor handled twice, whatever goes wrong on the way |
| `integration.migration_requests` | an agent that moves stays hidden from who asks, and private where it arrives |
| `integration.migration_answers` | the answers of an environment to each step of a move, the refused ones included |
| `integration.machine` | two processes of one machine: messages, a move, a request, and the death of one of them |
| `integration.machine.close` | a program ends at once, without waiting for its reader; it runs alone, for its timing |

One turn per `start()`: the tests decide which environment goes next, and give the same result every time.

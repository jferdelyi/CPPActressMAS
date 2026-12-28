# The examples

Twenty-one programs, in the order they are read. Each shows one idea; its README says how to run it, what you see, and
which functions it uses.

``` bash
cmake --preset core && cmake --build --preset core
build/core/Examples/Hello
```

## Learn

| Example | Program | The idea |
|---|---|---|
| [01-hello](01-hello/README.md) | `Hello` | one agent: its setup, its turns, its stop |
| [02-messages](02-messages/README.md) | `Messages` | two agents write to each other by name |
| [03-broadcast](03-broadcast/README.md) | `Broadcast` | a message to everyone, then to a group |
| [04-objects](04-objects/README.md) | `Objects` | a type of your own in a message |
| [05-observables](05-observables/README.md) | `Observables` | seeing the others without a message |
| [06-ask](06-ask/README.md) | `Ask` | the outside asks the system, which answers itself, through an agent, or opens one |
| [07-save-restore](07-save-restore/README.md) | `SaveRestore` | the state of an agent, saved and taken back |

## Link

| Example | Program | The idea |
|---|---|---|
| [08-migration](08-migration/README.md) | `Migration` | an agent moves to another environment, with its state |
| [09-network](09-network/README.md) | `Network` | two processes talk, on one machine or over Zenoh or MQTT |
| [10-admin](10-admin/README.md) | `Admin` | a running system, read from outside |
| [11-adapter](11-adapter/README.md) | `Adapter`, `AdapterMqtt` | an agent joined to a REST or MQTT bus |

## Model

| Example | Program | The idea |
|---|---|---|
| [12-contract-net](12-contract-net/README.md) | `ContractNet` | a call for proposals; the cheapest one wins |
| [13-game-of-life](13-game-of-life/README.md) | `GameOfLife` | a window; a grid, one agent per cell |
| [14-predator-prey](14-predator-prey/README.md) | `PredatorPrey` | agents are born and die |
| [15-explorers](15-explorers/README.md) | `Explorers` | five rules, no memory, and the samples come home |
| [16-fire-patrol](16-fire-patrol/README.md) | `FirePatrol` | an agent with beliefs, desires and intentions |
| [17-wanderers](17-wanderers/README.md) | `Wanderers`, `cam-wanderers` | another program draws the agents, and moves them by hand |
| [18-flock](18-flock/README.md) | `Flock` | a window; agents at any point of a plane |
| [19-rumour](19-rumour/README.md) | `Rumour` | agents without a place, tied by who knows whom |
| [20-market](20-market/README.md) | `Market` | a value that every agent reads and changes |
| [21-dispatch](21-dispatch/README.md) | `Dispatch` | orders in words, and a simulation that goes on after its turns |

Those numbered 13 to 16, and 18, open a window, with raylib, which the build fetches; `-DCAM_EXAMPLES_GUI=OFF` leaves them out.
All of them run offline: `09-network` goes over a network only when asked.

## The other folders

| Folder | What it holds |
|---|---|
| [`usages/`](usages/README.md) | short usages of single functions, quoted by the reference |
| [`window/`](window/README.md) | what the examples with a window share |
| [`Benchmarks/`](Benchmarks/README.md) | the first two benchmarks of the port |
| [`tests/`](tests/README.md) | the tests of the examples, and the comparison with the C# |

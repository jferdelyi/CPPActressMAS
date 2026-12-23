# CPPActressMAS: examples

Built with `-DBUILD_EXAMPLES=ON`, one executable each, in `build/<preset>/Examples/`.

## The examples, in the order they are read

Each shows one idea of CAM, in a program that reads from top to bottom; its README says how to run it, what it shows
and which functions of CAM it uses.

| Folder | Executable | The idea |
|---|---|---|
| [`01-hello/`](01-hello/README.md) | `Hello` | One agent in an environment: its setup, its turns, its stop |
| [`02-messages/`](02-messages/README.md) | `Messages` | Two agents write to each other by name, and answer their sender |
| [`03-broadcast/`](03-broadcast/README.md) | `Broadcast` | A message to every agent, then to a group by a fragment of their names |
| [`04-objects/`](04-objects/README.md) | `Objects` | A type of your own in a message, as a JSON value |
| [`05-observables/`](05-observables/README.md) | `Observables` | Seeing the others through their observables, without a message |
| [`06-ask/`](06-ask/README.md) | `Ask` | The world outside asks an agent and waits for its reply |
| [`07-save-restore/`](07-save-restore/README.md) | `SaveRestore` | Saving the state of an agent and taking it back |
| [`08-migration/`](08-migration/README.md) | `Migration` | An agent moves to another environment of the process, with its state |
| [`09-network/`](09-network/README.md) | `Network` | Two processes talk, on the machine bus or through Zenoh or MQTT |
| [`10-admin/`](10-admin/README.md) | `Admin` | A running system read from outside, through its administration channel |
| [`11-adapter/`](11-adapter/README.md) | `Adapter`, `AdapterMqtt` | One agent joined to the world outside, through REST or MQTT, without knowing which |
| [`12-contract-net/`](12-contract-net/README.md) | `ContractNet` | An interaction protocol: a call for proposals, the cheapest one accepted |
| [`13-game-of-life/`](13-game-of-life/README.md) | `GameOfLife` | A window in the program: the game of life, one agent per cell, which sees its neighbours through their observables |
| [`14-predator-prey/`](14-predator-prey/README.md) | `PredatorPrey` | Agents are born and die while the simulation runs; a window draws them and both populations over time |
| [`15-explorers/`](15-explorers/README.md) | `Explorers` | Reactive agents: explorers without memory bring samples back to their base, by five rules |
| [`16-fire-patrol/`](16-fire-patrol/README.md) | `FirePatrol` | A BDI agent: its beliefs, its desires, its intention and its plan, shown in a window |
| [`17-wanderers/`](17-wanderers/README.md) | `Wanderers`, and the window `cam-wanderers` (Rust) | A live demo of the tools, without a C# original: wandering agents in four environments, moved from one to another by drag and drop in a window |

## The ports of the examples of ActressMAS

C++ ports of the examples shipped with ActressMAS v3.1 (C#), until each is rewritten above. Each folder has its own
README with the C# example it ports and how far the port goes.

| Folder | Examples | Topic |
|---|---|---|
| [`MechanismDesign/`](MechanismDesign/README.md) | `MechanismDesign` | Taxes that make telling the truth the best choice (Clarke tax) |
| [`PrisonerDilemma/`](PrisonerDilemma/README.md) | `PrisonerDilemma` | Ten rounds of the prisoner's dilemma, tit for tat |
| [`Benchmarks/`](Benchmarks/README.md) | `PingPong`, `Skynet` | The two original C++ benchmarks |
| [`Features/`](Features/README.md) | `SharedText` | Features of the C++ port without a C# original: shared texts |

Their tests, and the tests that compare the ports of the C# examples with the C# originals, are in
[`tests/`](tests/README.md).

The examples run offline. The two processes of `09-network` meet on the machine bus by default; a Zenoh or MQTT
network can be given after the role (see its README). The inventory of the C# examples and of what remains to port is
kept outside the code, in the porting notes.

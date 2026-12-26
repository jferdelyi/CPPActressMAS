# The core: sources

Each source is at the path of its header in [`include/CPPActressMAS/`](../../include/CPPActressMAS/README.md), which says what each
file does. `Environment` has four: `Environment.cpp`; `EnvironmentMigration.cpp`, the moves of its agents;
`EnvironmentAgentRelay.cpp` and `EnvironmentMemberRelay.cpp`, its relays.

A few headers are here too. They are internal: not installed, and seen only by the core and its tests, through the
target `cam_core_internal`.

| File | What it holds |
|---|---|
| `detail/Admin.h` | the answers of the administration channel |
| `detail/DirectoryFold.h` | how an agent that comes, leaves or moves changes the presence of its environment |
| `detail/TestHooks.h` | where a test acts in the middle of the work of the core |
| [`transport/loopback/`](transport/loopback/README.md) | the transport between the programs of one machine |
| `transport/codec/CompactCodec.h`, `JsonCodec.h` | two of the three codecs |

Include every header as `<CPPActressMAS/...>`. A public header cannot include an internal one: the test `structure.headers`
refuses it.

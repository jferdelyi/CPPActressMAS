# Examples: first steps

Ports of the ActressMAS v3.1 `E00` examples.

| File | Executable | C# example | What it shows | Port |
|---|---|---|---|---|
| `Exemple5.cpp` | `Exemple5` | E00/Agents5 | Long setups, then actions; an agent stops as soon as its mailbox is empty. | complete, same behaviour as the C#: test `iso.Agents5` (parallel: invariants) |
| `SendingObjects.cpp` | `SendingObjects` | E00/SendingObjects | Objects carried by messages: sent as JSON objects, read back with `as_json`. | complete, same behaviour as the C#: test `iso.SendingObjects` (parallel: invariants) |

The ports print the texts of the C# (`Agent::format` for the messages) and use the names of its agents. The parallel
examples write each line in one piece (`cam::dotnet::write_line`, `tests/iso/DotNet.hpp`), as `Console.WriteLine`
does, so that the lines of two agents never mix. Random draws come from the seeds of the C# oracles (`CAM_SEED` in the
environment, 0 by default).


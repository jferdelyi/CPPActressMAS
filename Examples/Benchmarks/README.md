# The first benchmarks

The two benchmarks the port was first measured with, close to the examples E30 of ActressMAS.

| File | Program | What it measures |
|---|---|---|
| `PingPong.cpp` | `PingPong` | the messages between ten agents, five trials |
| `Skynet.cpp` | `Skynet` | a tree of 10 000 agents that add up their numbers (49 995 000) |

To measure for good, use [`tests/bench/`](../../tests/bench/README.md): its programs follow the C# exactly, these do not.

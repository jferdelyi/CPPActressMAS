# Performance

Measurements of CPPActressMAS against ActressMAS v3.1 (C#) and between its own transports and envelope codecs. Every
number below comes from a series run on one machine with alternated runs; a result is called faster only when the
quartiles of the two sides do not overlap. Medians are given with their first and third quartiles in parentheses.

## Method

- **Machine**: a Podman virtual machine on an Apple Silicon Mac (Linux arm64, 4 vCPU, 6 GiB), one container per run,
  Ubuntu 24.04, gcc 13.3, `-O3 -DNDEBUG` (the `bench` preset: static library, no transport, no `-march=native`). The
  numbers of a virtual machine are lower than those of the host; only the ratios compare from one series to another.
- **C#**: ActressMAS v3.1 (commit `eb0bb73` of [florinleon/ActressMas](https://github.com/florinleon/ActressMas)) under
  .NET 10.0.401 (runtime 10.0.12), in the same machine; C++ and C# runs alternate.
- **Timers**: inside the programs, around the same scope as the C# originals (`tests/bench/`, the measurement copies of
  the C# E30 benchmarks and of two models of Antelmi et al.).
- **Regular check**: the CI compares the C++ with the C# every Tuesday, on a shared machine.
- **Sizes**: the times of the C# at small sizes include its just-in-time compilation, which overstates the lead of
  the C++ there.

## C++ against C# (2026-12-26)

Benchmarks E30 of ActressMAS v3.1 and their variants, 7 to 9 runs, the first run or the first trial of each run left
out. Times in ms (lower is better), throughputs in messages per ms (higher is better).

| Benchmark | C++ | C# | C++ faster |
|---|---|---|---|
| Skynet (ms) | 5.9 (5.5 / 6.0) | 32.0 (31.0 / 32.0) | ×5.4 |
| SkynetNumeric (ms) | 13.3 (13.2 / 13.3) | 75.0 (74.0 / 76.0) | ×5.6 |
| PingPong, parallel (msg/ms) | 24 691 (24 430 / 24 814) | 11 098 (10 700 / 11 202) | ×2.2 |
| PingPong, sequential (msg/ms) | 28 344 (28 123 / 29 386) | 11 900 (11 861 / 11 979) | ×2.4 |
| PingPong by pairs, parallel (msg/ms) | 21 603 (20 969 / 22 384) | 4 317 (3 679 / 4 538) | ×5.0 |
| PingPong by pairs, sequential (msg/ms) | 18 720 (18 678 / 18 832) | 5 544 (5 513 / 5 552) | ×3.4 |

In parallel mode the number of messages exchanged depends on the scheduling of the threads, in C# as in C++.

**Scaling**: Wolf, Sheep and Grass (WSG) and Flockers of Antelmi et al. (*Applied Sciences* 13(1), 13, 2023), 200
turns, times in ms. The first C++ column keeps its own map of the agents, as the C# does; the second one stands on the
grid of the library ([Grid](../API.md#grid)). 7 runs for 1 000 agents, 2 for 128 000: their ranges never meet those of
the C#.

| Agents | Flockers C++ | on the grid | Flockers C# | WSG C++ | on the grid | WSG C# |
|---|---|---|---|---|---|---|
| 1 000 | 13.1 (×10) | 13.5 | 131.3 | 20.5 (×5.1) | 19.8 | 104.6 |
| 4 000 | 47.5 (×6.5) | 48.9 | 310.1 | 83.4 (×5.2) | 81.8 | 437.2 |
| 16 000 | 188.6 (×6.7) | 188.3 | 1 267.1 | 402.3 (×6.1) | 406.7 | 2 445.2 |
| 64 000 | 1 237.0 (×7.2) | 1 042.3 | 8 954.3 | 3 042.0 (×4.9) | 3 301.6 | 14 989.8 |
| 128 000 | 3 469.7 (×6.3) | 2 769.4 | 21 794.8 | 8 096.0 (×4.3) | 9 345.7 | 34 620.0 |

Against a map written for the model, the grid costs 3 % at most on Flockers up to 16 000 agents, then takes 16 to 20 %
less time. On WSG the two are within 3 % up to 16 000 agents, then the grid loses 9 to 15 %: the kind of a neighbour is
read from the agent, when a map written for the model keeps it in the cell.

**One mechanism at a time** (`bench_Turns` and `bench_Churn`, and the same programs written in C#), 5 to 9 runs, median
times in ms. The quartiles never meet those of the C#.

| Work | C++ | C# | Sequential C++ | Sequential C# |
|---|---|---|---|---|
| 1 000 light agents, 2 000 turns | 5.7 (×45) | 253 | 13.0 (×16) | 211 |
| 100 000 light agents, 20 turns | 24.8 (×30) | 736 | 31.0 (×10) | 322 |
| 1 slow agent in 100, 10 000 agents | 37.4 (×3.1) | 117 | 130 (×2.9) | 374 |
| 2 000 agents that look at all the others, 5 turns | 10.7 (×102) | 1 091 | 27.9 (×35) | 987 |
| 50 000 agents added in one turn | 34.5 (×3.5) | 119 | 33.9 (×2.4) | 81 |
| 20 000 agents that stop | 7.5 (×10) | 77 | 6.9 (×3.3) | 23 |
| a text of 2 000 characters to 2 000 agents, 98 times | 31.8 (×1.9) | 61 | 6.3 (×7.5) | 47 |
| 1 000 agents that write to ten others | 11.0 (×15) | 163 | 37.9 (×3.5) | 131 |
| a structure sent to another agent, 198 000 times | 17.7 (×4.5) | 80 | 50.7 (×1.4) | 73 |
| a value of the environment read 500 000 times | 1.4 (×67) | 96 | 3.1 (×26) | 79 |
| a random agent asked for 200 000 times | 21.8 (×37) | 807 | 11.6 (×43) | 503 |
| 1 000 agents looked for by a part of their name | 41.7 (×6.6) | 275 | 154 (×3.5) | 543 |

With many agents the time goes to the memory more than to the computation. In a random order the next agent is seldom
in the cache of the processor, so a turn asks for it four agents ahead,
and for the cells around it on its grid two agents ahead.

## Which mode is the fastest

**`Parallel`, the default, in most cases**, even with agents that do very little: a turn wakes only the threads it
needs. `Sequential` wins when there are only a few light agents, or when almost all the work is to send. Times in ms,
on 4 processors (`bench_Turns`, 6 runs):

| Work | `Parallel` | `Sequential` | `SequentialRandom` |
|---|---|---|---|
| 10 000 agents, 1 in 100 much slower, 50 turns | **94.8** | 333.2 | 335.5 |
| 2 000 agents that each look at all the others, 5 turns | **10.7** | 27.9 | 30.6 |
| 100 000 agents that do eight additions, 50 turns | **37.3** | 51.6 | 113.6 |
| 1 000 agents that do eight additions, 2 000 turns | **6.0** | 13.4 | 21.2 |
| 20 agents that do eight additions, 20 000 turns | 14.2 | **4.5** | 6.3 |
| a text of 2 000 characters to 2 000 agents, 200 times | 57.3 | **12.7** | 18.7 |

## What the last change brought (2026-12-26)

The same day, before and after, same machine. What an agent shows is now a type of the program, that the others read
where it is, in place of a copy in JSON per agent. An agent takes 128 bytes, 208 before, and a turn without a message
no longer goes through the code that treats one. A turn boundary where nothing arrives takes no lock. After a turn
shorter than 32 µs, the next one calls three threads only, and the others if it lasts.

| Work | Before (ms) | After (ms) | Faster |
|---|---|---|---|
| 100 agents that look at all the others, `Parallel` | 14.3 (14.2 / 14.4) | 1.8 (1.7 / 2.6) | ×7.8 |
| 2 000 agents, the same | 46.9 (46.4 / 47.5) | 10.9 (10.6 / 11.0) | ×4.3 |
| 2 000 agents, the same, `Sequential` | 186.0 (184.8 / 186.8) | 28.3 (26.1 / 28.4) | ×6.6 |
| 100 000 light agents, `Parallel` | 52.3 (51.7 / 64.9) | 27.4 (27.3 / 33.0) | ×1.9 |
| 1 000 light agents, `Sequential` | 19.4 (19.4 / 19.6) | 13.1 (13.0 / 13.2) | ×1.5 |
| 1 000 light agents, `Parallel` | 18.2 (18.0 / 18.2) | 13.8 (13.7 / 14.0) | ×1.3 |
| WSG, 16 000 agents | 472.7 (469.4 / 476.2) | 383.5 (382.6 / 388.8) | ×1.23 |
| Skynet | 5.1 (5.0 / 5.1) | 4.4 (4.3 / 4.6) | ×1.16 |
| 50 000 agents added in one turn | 37.4 (37.1 / 37.6) | 33.0 (32.7 / 33.9) | ×1.13 |
| Flockers, 16 000 agents | 207.6 (206.9 / 209.5) | 184.9 (184.5 / 186.0) | ×1.12 |

Under macOS, on ten cores, 1 000 light agents in `Parallel` mode go from 53.3 to 12.5 ms and 20
of them from 58.2 to 13.2 ms: ×4, for their turns no longer wake nine threads.

## C++ against itself since October

The same series also ran the C++ of 2026-10-31 (commit `76eee40`):

| Benchmark | October | December | Change |
|---|---|---|---|
| Flockers, 128 000 agents (ms) | 10 422 (10 376 / 10 469) | 3 470 (3 465 / 3 474) | 67 % less time |
| WSG, 128 000 agents (ms) | 19 873 (19 857 / 19 889) | 8 096 (8 092 / 8 100) | 59 % less time |
| PingPong by pairs, parallel (msg/ms) | 9 463 (7 694 / 10 100) | 21 603 (20 969 / 22 384) | 128 % more messages |
| SkynetNumeric (ms) | 15.5 (15.2 / 15.6) | 13.3 (13.2 / 13.3) | 14 % less time |
| PingPong, parallel (msg/ms) | 22 923 (22 231 / 23 302) | 24 691 (24 430 / 24 814) | 8 % more messages |
| PingPong by pairs, sequential (msg/ms) | 18 192 (17 984 / 18 258) | 18 720 (18 678 / 18 832) | 3 % more messages |
| 2 000 agents that look at all the others (ms) | 57.8 | 10.7 | 82 % less time |
| a structure sent to another agent, sequential (ms) | 70.8 | 50.7 | 28 % less time |

Skynet and PingPong in sequential mode did not change: the quartiles overlap. **A program that starts takes about 0.2 ms
more**, and 1 MB: its first environment now looks for the other programs of the machine. One that follows it within a
second finds this link still open.

## Transports (2026-12-25)

Two environments, each with its own transport instance, a ping agent and a pong agent answering by id; a round trip
costs at least two turn boundaries. 10 runs of 5 trials of 500 round trips, the first run and the first trial of each
left out, envelope codec `protobuf`, same machine, built with the MQTT and Zenoh transports:

| Transport | Round trip (µs) |
|---|---|
| loopback, in one process, serializing (no socket) | 15 (12 / 20) |
| loopback, between two processes of the machine | 13 (11 / 20) |
| `zenoh://`, two peers on 127.0.0.1 | 130 (127 / 133) |
| `mqtt://`, Mosquitto 2 on the same host, QoS 1 | 277 (213 / 339) |

The two loopback rows overlap: neither is faster. Zenoh is the fastest network transport and the least dispersed.

## Envelope codecs (2026-10-04)

One message envelope (four identifiers, a content of 0, 64 or 1 024 bytes), 200 000 encodings then 200 000 decodings
per codec and size, decoding included its validation; 9 runs, ns per operation:

| Codec | Content (bytes) | Encode (ns) | Decode (ns) | Bytes on the wire |
|---|---|---|---|---|
| `protobuf` (default) | 0 | 129 | 248 | 205 |
| `protobuf` | 1 024 | 147 | 284 | 1 233 |
| `compact` | 0 | 185 | 258 | 240 |
| `compact` | 1 024 | 263 | 297 | 1 264 |
| `json` | 0 | 5 947 | 6 201 | 535 |
| `json` | 1 024 | 13 231 | 15 724 | 1 903 |

`protobuf`, written and read by the project without libprotobuf, is the default: it is the smallest and the fastest.
`json` is meant for reading the wire and for the simplest clients.

## Running the benchmarks

```bash
cmake --workflow --preset bench
build/bench/tests/bench/bench_Skynet
build/bench/tests/bench/bench_PingPong --sequential --trials 5
build/bench/tests/bench/bench_Wsg --agents 128000
build/bench/tests/bench/bench_Transport --transport loopback
```

The options of each program, and the `perf.vs_csharp` tests that compare the C++ with a reference of the C# measured on
the same machine, are described in [tests/bench/README.md](../tests/bench/README.md).

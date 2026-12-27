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
| Skynet (ms) | 4.7 (4.7 / 4.9) | 32.0 (31.0 / 32.0) | ×6.7 |
| SkynetNumeric (ms) | 11.8 (11.7 / 11.8) | 74.0 (73.0 / 74.0) | ×6.3 |
| PingPong, parallel (msg/ms) | 25 047 (24 992 / 25 245) | 11 631 (11 398 / 11 819) | ×2.2 |
| PingPong, sequential (msg/ms) | 29 386 (29 266 / 30 250) | 11 745 (11 650 / 11 959) | ×2.5 |
| PingPong by pairs, parallel (msg/ms) | 22 923 (22 168 / 23 202) | 4 383 (4 270 / 4 531) | ×5.2 |
| PingPong by pairs, sequential (msg/ms) | 19 209 (19 146 / 19 309) | 5 533 (5 522 / 5 540) | ×3.5 |

In parallel mode the number of messages exchanged depends on the scheduling of the threads, in C# as in C++.

**Scaling**: Wolf, Sheep and Grass (WSG) and Flockers of Antelmi et al. (*Applied Sciences* 13(1), 13, 2023), 200
turns, times in ms. The first C++ column keeps its own map of the agents, as the C# does; the second one stands on the
grid of the library ([Grid](../API.md#spaces)). 7 runs for 1 000 agents, 2 for 128 000: their ranges never meet those of
the C#.

| Agents | Flockers C++ | on the grid | Flockers C# | WSG C++ | on the grid | WSG C# |
|---|---|---|---|---|---|---|
| 1 000 | 13.2 (×9.6) | 13.8 | 127 | 19.9 (×6.3) | 18.3 | 126 |
| 4 000 | 48.8 (×6.0) | 50.3 | 292 | 80.8 (×5.5) | 73.0 | 441 |
| 16 000 | 194 (×6.4) | 196 | 1 246 | 374 (×5.6) | 364 | 2 111 |
| 64 000 | 1 256 (×7.0) | 1 051 | 8 822 | 2 608 (×5.7) | 2 821 | 14 822 |
| 128 000 | 3 525 (×6.2) | 2 795 | 21 878 | 6 899 (×5.0) | 7 780 | 34 543 |

Against a map written for the model, the grid costs 1 to 4 % on Flockers up to 16 000 agents, then takes 16 to 21 %
less time. On WSG it takes 3 to 10 % less time up to 16 000 agents, then loses 8 to 13 %: the kind of a neighbour is
read from the agent, when a map written for the model keeps it in the cell.

**One mechanism at a time** (`bench_Turns` and `bench_Churn`, and the same programs written in C#), 5 to 9 runs, median
times in ms. The quartiles never meet those of the C#.

| Work | C++ | C# | Sequential C++ | Sequential C# |
|---|---|---|---|---|
| 1 000 light agents, 2 000 turns | 5.5 (×46) | 255 | 12.7 (×16) | 210 |
| 100 000 light agents, 20 turns | 20.5 (×36) | 730 | 25.4 (×13) | 321 |
| 1 slow agent in 100, 10 000 agents | 37.1 (×4.6) | 169 | 129 (×2.8) | 362 |
| 2 000 agents that look at all the others, 5 turns | 10.6 (×102) | 1 082 | 24.3 (×41) | 989 |
| 50 000 agents added in one turn | 19.4 (×6.1) | 118 | 18.7 (×4.4) | 81.2 |
| 20 000 agents that stop | 6.9 (×11) | 74.6 | 5.9 (×3.8) | 22.3 |
| a text of 2 000 characters to 2 000 agents, 98 times | 11.0 (×5.6) | 61.9 | 5.4 (×8.7) | 47.0 |
| 1 000 agents that write to ten others | 12.5 (×13) | 163 | 37.1 (×3.5) | 128 |
| a structure sent to another agent, 198 000 times | 17.0 (×4.6) | 78.4 | 49.8 (×1.5) | 73.0 |
| a value of the environment read 500 000 times | 1.3 (×74) | 96.8 | 2.9 (×27) | 78.5 |
| a random agent asked for 200 000 times | 21.2 (×35) | 746 | 11.0 (×47) | 513 |
| 1 000 agents looked for by a part of their name | 41.0 (×6.9) | 282 | 151 (×3.7) | 552 |

With many agents the time goes to the memory more than to the computation. In a random order the next agent is seldom
in the cache of the processor, so a turn asks for it four agents ahead,
and for the boxes around it in its space two agents ahead.

## Which mode is the fastest

**`Parallel`, the default, in most cases**, even with agents that do very little: a turn wakes only the threads it
needs. `Sequential` wins when there are only a few light agents, or when almost all the work is to send. Times in ms,
on 4 processors (`bench_Turns`, 5 runs):

| Work | `Parallel` | `Sequential` | `SequentialRandom` |
|---|---|---|---|
| 10 000 agents, 1 in 100 much slower, 20 turns | **37.1** | 129 | 130 |
| 2 000 agents that each look at all the others, 5 turns | **10.6** | 24.3 | 25.8 |
| 100 000 agents that do eight additions, 20 turns | **20.5** | 25.4 | 52.8 |
| 1 000 agents that do eight additions, 2 000 turns | **5.5** | 12.7 | 22.9 |
| 20 agents that do eight additions, 20 000 turns | 12.8 | **3.4** | 5.9 |
| a text of 2 000 characters to 2 000 agents, 98 times | 11.0 | **5.4** | 8.7 |

## What the last change brought (2026-12-26)

The same day, before and after, same machine. What an agent shows is now a type of the program, that the others read
where it is, in place of a copy in JSON per agent. An agent takes 128 bytes, 208 before, a turn boundary where nothing
arrives takes no lock, and the memory that one thread frees goes back to the one that takes it. An environment looks
for the other programs of the machine only when asked to.

| Work | Before (ms) | After (ms) | Faster |
|---|---|---|---|
| 100 agents that look at all the others | 7.9 (7.8 / 7.9) | 0.70 (0.68 / 0.77) | ×11 |
| 2 000 agents, the same, `Sequential` | 188.6 (188.2 / 190.6) | 24.6 (24.4 / 24.8) | ×7.7 |
| 2 000 agents, the same | 43.8 (43.7 / 45.2) | 10.6 (10.4 / 10.8) | ×4.1 |
| 100 000 light agents | 49.7 (48.6 / 50.0) | 20.6 (20.6 / 20.6) | ×2.4 |
| 50 000 agents added in one turn | 38.6 (38.5 / 38.8) | 19.2 (19.1 / 19.3) | ×2.0 |
| a text of 2 000 characters to 2 000 agents, 58 times | 12.0 (11.0 / 18.4) | 6.6 (6.5 / 6.7) | ×1.8 |
| Skynet | 5.2 (5.0 / 5.4) | 3.6 (3.6 / 3.7) | ×1.4 |
| 1 000 light agents | 7.5 (7.4 / 7.6) | 5.5 (5.4 / 5.6) | ×1.4 |
| WSG, 16 000 agents | 481.7 (480.1 / 487.1) | 374.6 (373.1 / 376.0) | ×1.3 |
| PingPong by pairs | 10.0 (10.0 / 10.2) | 8.4 (8.3 / 8.4) | ×1.2 |
| Flockers, 16 000 agents | 212.6 (212.5 / 213.1) | 195.3 (194.9 / 195.6) | ×1.09 |

Under macOS, on ten cores, the 41 measures made against the C++ of October are all faster, from ×1.01 to ×83.

## C++ against itself since October

The same series also ran the C++ of 2026-10-31 (commit `76eee40`):

| Benchmark | October | December | Change |
|---|---|---|---|
| Flockers, 128 000 agents (ms) | 10 437 (10 417 / 10 458) | 3 525 (3 519 / 3 530) | 66 % less time |
| WSG, 128 000 agents (ms) | 19 946 (19 890 / 20 001) | 6 899 (6 847 / 6 950) | 65 % less time |
| 50 000 agents added in one turn (ms) | 1 755 (1 755 / 1 765) | 19.4 (19.3 / 19.6) | 99 % less time |
| a text to 2 000 agents, 98 times (ms) | 90.0 (90.0 / 91.7) | 11.0 (10.8 / 11.1) | 88 % less time |
| 2 000 agents that look at all the others (ms) | 58.0 (57.4 / 58.1) | 10.6 (10.5 / 10.9) | 82 % less time |
| a structure sent to another agent, sequential (ms) | 70.9 (70.7 / 71.8) | 49.8 (49.8 / 50.0) | 30 % less time |
| SkynetNumeric (ms) | 15.2 (15.1 / 15.3) | 11.8 (11.7 / 11.8) | 22 % less time |
| Skynet (ms) | 6.0 (5.9 / 6.1) | 4.7 (4.7 / 4.9) | 21 % less time |
| PingPong by pairs, parallel (msg/ms) | 10 284 (9 563 / 10 427) | 22 923 (22 168 / 23 202) | 123 % more messages |
| PingPong, parallel (msg/ms) | 23 121 (22 969 / 23 716) | 25 047 (24 992 / 25 245) | 8 % more messages |
| PingPong by pairs, sequential (msg/ms) | 18 160 (18 065 / 18 253) | 19 209 (19 146 / 19 309) | 6 % more messages |
| PingPong, sequential (msg/ms) | 28 456 (28 123 / 29 030) | 29 386 (29 266 / 30 250) | 3 % more messages |

Of 75 measures of the same kind, 72 are faster than in October, 3 are equal (the quartiles overlap, or the gap is under
1 %), none is slower. Five of the smallest examples take 6 to 16 µs more to start, out of 0.6 ms: an environment joins
the others of its program.

## Another allocator

A program that creates and drops many agents gains from an allocator made for many threads. The option `CAM_MIMALLOC`
offers [mimalloc](https://github.com/microsoft/mimalloc) 3.7.2 to the programs that ask for it
([how](../allocator/README.md)); the library does not depend on it. The same programs without and with it, 9 runs,
median times in ms (`=`: the quartiles overlap):

| Work | Linux | with mimalloc | | macOS, 10 cores | with mimalloc | |
|---|---|---|---|---|---|---|
| WSG, 16 000 agents | 371 | 296 | ×1.26 | 339 | 304 | ×1.11 |
| 50 000 agents added in one turn | 18.4 | 14.8 | ×1.24 | 11.8 | 10.8 | ×1.10 |
| Skynet | 3.6 | 3.1 | ×1.17 | 5.7 | 3.9 | ×1.46 |
| SkynetNumeric | 10.4 | 9.4 | ×1.11 | 8.7 | 8.1 | ×1.08 |
| 100 000 light agents | 19.8 | 18.2 | ×1.09 | 9.2 | 9.1 | = |
| a text of 2 000 characters to 2 000 agents, 58 times | 6.5 | 6.2 | ×1.04 | 13.7 | 13.2 | ×1.03 |
| WSG on the grid, 16 000 agents | 357 | 352 | ×1.01 | 286 | 283 | = |
| Flockers, 16 000 agents | 190 | 189 | = | 175 | 176 | = |
| PingPong by pairs | 8.2 | 8.4 | = | 18.6 | 18.5 | = |

Nothing is slower, in `Sequential` either. A program takes about 10 MiB more under macOS, 0 to 12 MiB more under Linux.

**Keep the huge pages of Linux off**, as the option does (`MI_ALLOW_THP`). mimalloc 3 turns them on by itself: births
then take 17 % less time still, but a text sent to 2 000 agents in `Sequential` takes 1.7 times as long as without
mimalloc.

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

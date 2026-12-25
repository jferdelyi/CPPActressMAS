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

## C++ against C# (2026-12-25)

Benchmarks E30 of ActressMAS v3.1, 15 runs, the first one (Skynet) or the first trial of each run (PingPong) left out.
Times in ms (lower is better), throughputs in messages per ms (higher is better).

| Benchmark | C++ | C# | C++ faster |
|---|---|---|---|
| Skynet (ms) | 6.6 (6.3 / 6.8) | 32.0 (31.0 / 33.8) | ×4.8 |
| SkynetNumeric (ms) | 15.5 (15.3 / 15.8) | 73.0 (73.0 / 74.0) | ×4.7 |
| PingPong, parallel (msg/ms) | 22 075 (20 953 / 22 962) | 10 397 (8 012 / 11 303) | ×2.1 |
| PingPong, sequential (msg/ms) | 27 271 (26 469 / 28 123) | 13 444 (8 899 / 17 474) | ×2.0 |
| PingPong by pairs, parallel (msg/ms) | 18 918 (17 721 / 19 328) | 4 502 (3 726 / 4 804) | ×4.2 |
| PingPong by pairs, sequential (msg/ms) | 15 684 (15 393 / 15 804) | 5 590 (5 242 / 5 813) | ×2.8 |

The sequential PingPong of the C# varies much from one trial to the next: another series of the same day gave ×1.6.
In parallel mode the number of messages exchanged depends on the scheduling of the threads, in C# as in C++.

**Scaling**: Wolf, Sheep and Grass (WSG) and Flockers of Antelmi et al. (*Applied Sciences* 13(1), 13, 2023), 200
turns, 5 runs per size, times in ms:

| Agents | WSG C++ | WSG C# | Ratio | Flockers C++ | Flockers C# | Ratio |
|---|---|---|---|---|---|---|
| 1 000 | 24.4 | 112.9 | ×4.6 | 14.5 | 129.5 | ×8.9 |
| 4 000 | 91.6 | 465.1 | ×5.1 | 52.2 | 297.7 | ×5.7 |
| 16 000 | 489.2 | 2 283.9 | ×4.7 | 213.4 | 1 260.9 | ×5.9 |
| 64 000 | 3 927.4 | 14 626.9 | ×3.7 | 1 447.6 | 8 835.6 | ×6.1 |
| 128 000 | 9 997.5 (9 959 / 10 052) | 34 798.3 (34 507 / 34 961) | ×3.5 | 3 912.3 (3 891 / 3 919) | 21 445.1 (21 358 / 21 497) | ×5.5 |

With many agents the time goes to the memory more than to the computation. In a random order the next agent is
seldom in the cache of the processor, so a turn asks for it four agents ahead.

## Which mode is the fastest

**`Parallel`, the default, in most cases**, even with agents that do very little: a turn wakes only the threads it needs.
`Sequential` wins when there are only a few light agents, or when almost all the work is to send. Times in ms, on 4
processors (`bench_Turns`, 6 runs):

| Work | `Parallel` | `Sequential` | `SequentialRandom` |
|---|---|---|---|
| 10 000 agents, 1 in 100 much slower, 50 turns | **97.1** | 338.1 | 340.5 |
| 2 000 agents that each look at all the others, 5 turns | **47.6** | 188.1 | 228.9 |
| 100 000 agents that do eight additions, 50 turns | **63.5** | 86.6 | 210.8 |
| 1 000 agents that do eight additions, 2 000 turns | **9.4** | 20.4 | 27.3 |
| 20 agents that do eight additions, 20 000 turns | 20.6 | **10.1** | 11.8 |
| a text of 2 000 characters to 2 000 agents, 200 times | 63.8 | **15.6** | 20.7 |

## What the last change brought (2026-12-25)

The same day, before and after, same machine. An agent added in the turn, a random agent, the observables and a long text
sent to many are now found, drawn, read and shared without a search or a copy per agent. In `Parallel` mode, each thread
starts with its share of the agents and helps the others once it has finished; a short turn no longer wakes every thread.

| Work | Before (ms) | After (ms) | Faster |
|---|---|---|---|
| 5 000 agents that ask for a random agent, `Sequential` | 652.0 (648 / 655) | 8.4 (8.3 / 8.5) | ×78 |
| the same, `Parallel` | 244.7 (242 / 248) | 11.9 (11.8 / 15.6) | ×20 |
| 1 000 light agents, `Parallel` | 105.6 (93.8 / 132) | 9.4 (8.6 / 11.5) | ×11 |
| 10 000 agents added in one turn, each sent a message | 59.9 (59.5 / 60.5) | 6.6 (6.4 / 6.7) | ×9.1 |
| 100 000 light agents, `Parallel` | 461.7 (457 / 523) | 63.5 (60.2 / 65.0) | ×7.3 |
| 2 000 agents that look at all the others, `Parallel` | 289.7 (154 / 447) | 47.6 (45.7 / 48.6) | ×6.1 |
| a text of 2 000 characters to 2 000 agents | 39.9 (39.6 / 40.1) | 15.6 (15.6 / 15.6) | ×2.6 |
| Skynet | 9.2 (9.0 / 9.3) | 6.6 (6.3 / 6.8) | ×1.4 |
| WSG, 128 000 agents | 13 331 (13 268 / 13 360) | 9 998 (9 959 / 10 052) | ×1.3 |
| Flockers, 128 000 agents | 4 337 (4 325 / 4 338) | 3 912 (3 891 / 3 919) | ×1.1 |

PingPong did not change, in either mode: the quartiles overlap. In PingPong by pairs, the parallel mode carries 68 % more
messages.

## C++ against itself since October

The same series also ran the C++ of 2026-10-27 (commit `fbe0735`):

| Benchmark | October | December | Change |
|---|---|---|---|
| Flockers, 128 000 agents (ms) | 10 325 (10 297 / 10 384) | 3 912 (3 891 / 3 919) | 62 % less time |
| WSG, 128 000 agents (ms) | 20 625 (20 561 / 20 786) | 9 998 (9 959 / 10 052) | 52 % less time |
| PingPong by pairs, parallel (msg/ms) | 9 652 (8 155 / 10 651) | 18 918 (17 721 / 19 328) | 96 % more messages |
| PingPong by pairs, sequential (msg/ms) | 17 690 (17 476 / 17 960) | 15 684 (15 393 / 15 804) | 11 % fewer messages |

Skynet, SkynetNumeric and the two PingPong show no difference: their quartiles overlap. In PingPong by pairs, an
environment that starts now tells the others about its agents, those that wait for their first turn included. It is
paid once per agent, and these runs are short.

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

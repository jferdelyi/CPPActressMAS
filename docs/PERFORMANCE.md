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
| Skynet (ms) | 8.7 (8.5 / 8.8) | 31.0 (30.0 / 31.8) | ×3.5 |
| SkynetNumeric (ms) | 16.7 (16.6 / 16.8) | 71.5 (71.0 / 73.5) | ×4.3 |
| PingPong, parallel (msg/ms) | 22 321 (21 575 / 23 055) | 11 125 (10 410 / 11 649) | ×2.0 |
| PingPong, sequential (msg/ms) | 27 271 (26 469 / 28 569) | 16 746 (8 899 / 17 646) | ×1.6 |
| PingPong by pairs, parallel (msg/ms) | 12 822 (11 053 / 13 005) | 4 673 (4 366 / 4 874) | ×2.7 |
| PingPong by pairs, sequential (msg/ms) | 15 323 (15 104 / 15 539) | 5 600 (5 081 / 5 883) | ×2.7 |

In parallel mode the number of messages exchanged depends on the scheduling of the threads, in C# as in C++.

**Scaling**: Wolf, Sheep and Grass (WSG) and Flockers of Antelmi et al. (*Applied Sciences* 13(1), 13, 2023), 200
turns, 5 runs per size, times in ms:

| Agents | WSG C++ | WSG C# | Ratio | Flockers C++ | Flockers C# | Ratio |
|---|---|---|---|---|---|---|
| 1 000 | 29.0 | 111.8 | ×3.9 | 20.3 | 125.3 | ×6.2 |
| 4 000 | 111.8 | 425.3 | ×3.8 | 81.8 | 294.0 | ×3.6 |
| 16 000 | 775.4 | 2 211.8 | ×2.9 | 390.5 | 1 202.5 | ×3.1 |
| 64 000 | 7 070.1 | 14 230.7 | ×2.0 | 3 869.2 | 8 546.7 | ×2.2 |
| 128 000 | 19 771.5 (19 723 / 20 099) | 33 857.5 (33 451 / 34 404) | ×1.7 | 10 535.0 (10 446 / 10 752) | 21 098.0 (21 093 / 21 217) | ×2.0 |

The C++ is faster at every size, but its lead shrinks with the number of agents: at 128 000 agents most of the time goes
to the code of the models themselves.

## C++ against itself since October

The same series also ran the C++ of 2026-10-27 (commit `fbe0735`). Part of the speed was given up, mostly for a
behaviour closer to the C# or safer:

| Benchmark | October | December | Change |
|---|---|---|---|
| Skynet (ms) | 5.7 (5.7 / 6.0) | 8.7 (8.5 / 8.8) | 52 % more time |
| SkynetNumeric (ms) | 14.9 (14.8 / 15.1) | 16.7 (16.6 / 16.8) | 12 % more time |
| PingPong by pairs, sequential (msg/ms) | 17 684 (17 464 / 17 868) | 15 323 (15 104 / 15 539) | 13 % fewer messages |
| Flockers, 1 000 to 128 000 agents | | | 4 to 7 % more time |
| PingPong by pairs, parallel (msg/ms) | 10 278 (8 786 / 10 654) | 12 822 (11 053 / 13 005) | 25 % more messages |
| WSG, 128 000 agents (ms) | 20 396 (20 366 / 20 582) | 19 772 (19 723 / 20 099) | 3 % less time |

The other benchmarks show no difference: their quartiles overlap.

- **Skynet**: a `Parallel` environment runs its agents in the order of the C#. The table that gives this order follows
  every agent that is born or dies, and Skynet does little else.
- **PingPong by pairs**: an environment that starts tells the others about its agents, those that wait for their first
  turn included. It is paid once per agent, and these runs are short.
- **Flockers**: no single cause; the number of instructions grew over several changes, first with the copies that
  protect the observables from races.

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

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
| Skynet (ms) | 9.1 (8.7 / 9.7) | 31.5 (30.0 / 32.8) | ×3.5 |
| SkynetNumeric (ms) | 15.6 (15.5 / 15.7) | 73.0 (72.0 / 74.0) | ×4.7 |
| PingPong, parallel (msg/ms) | 21 552 (20 481 / 22 235) | 10 776 (9 473 / 11 452) | ×2.0 |
| PingPong, sequential (msg/ms) | 27 271 (26 469 / 28 123) | 12 722 (8 910 / 17 474) | ×2.1 |
| PingPong by pairs, parallel (msg/ms) | 12 182 (9 945 / 12 935) | 4 606 (4 289 / 4 818) | ×2.6 |
| PingPong by pairs, sequential (msg/ms) | 15 265 (15 076 / 15 565) | 5 546 (5 015 / 5 796) | ×2.8 |

The sequential PingPong of the C# varies much from one trial to the next: another series of the same day gave ×1.6.
In parallel mode the number of messages exchanged depends on the scheduling of the threads, in C# as in C++.

**Scaling**: Wolf, Sheep and Grass (WSG) and Flockers of Antelmi et al. (*Applied Sciences* 13(1), 13, 2023), 200
turns, 5 runs per size (7 for the two smallest), times in ms:

| Agents | WSG C++ | WSG C# | Ratio | Flockers C++ | Flockers C# | Ratio |
|---|---|---|---|---|---|---|
| 1 000 | 26.4 | 113.3 | ×4.3 | 14.8 | 128.0 | ×8.6 |
| 4 000 | 103.3 | 462.9 | ×4.5 | 54.3 | 299.5 | ×5.5 |
| 16 000 | 610.4 | 2 396.4 | ×3.9 | 236.5 | 1 361.9 | ×5.8 |
| 64 000 | 5 068.7 | 15 064.0 | ×3.0 | 1 643.3 | 8 761.9 | ×5.3 |
| 128 000 | 13 331.3 (13 276 / 13 356) | 34 124.5 (33 707 / 34 373) | ×2.6 | 4 319.0 (4 287 / 4 356) | 21 694.6 (21 669 / 21 784) | ×5.0 |

With many agents the time goes to the memory more than to the computation. In a random order the next agent is
seldom in the cache of the processor, so a turn asks for it four agents ahead.

## C++ against itself since October

The same series also ran the C++ of 2026-10-27 (commit `fbe0735`):

| Benchmark | October | December | Change |
|---|---|---|---|
| Flockers, 128 000 agents (ms) | 10 371 (10 366 / 10 375) | 4 319 (4 287 / 4 356) | 58 % less time |
| WSG, 128 000 agents (ms) | 20 798 (20 795 / 20 916) | 13 331 (13 276 / 13 356) | 36 % less time |
| SkynetNumeric (ms) | 15.1 (15.1 / 15.3) | 15.6 (15.5 / 15.7) | 3 % more time |
| PingPong by pairs, sequential (msg/ms) | 17 665 (17 316 / 17 805) | 15 265 (15 076 / 15 565) | 14 % fewer messages |
| Skynet (ms) | 6.0 (5.8 / 6.1) | 9.1 (8.7 / 9.7) | 52 % more time |

Flockers gains at every size, from 22 % at 1 000 agents, and WSG from 16 000 agents. The other benchmarks show no
difference: their quartiles overlap. Where speed was given up, it was for a behaviour closer to the C# or safer:

- **Skynet**: a `Parallel` environment runs its agents in the order of the C#. The table that gives this order follows
  every agent that is born or dies, and Skynet does little else.
- **PingPong by pairs**: an environment that starts tells the others about its agents, those that wait for their first
  turn included. It is paid once per agent, and these runs are short.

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

# The benchmarks

They follow the C# benchmarks of ActressMAS v3.1: the same work, the same thing timed. The results are in
[docs/PERFORMANCE.md](../../docs/PERFORMANCE.md).

``` bash
cmake --workflow --preset bench
build/bench/tests/bench/bench_Skynet
```

| Program | What it measures |
|---|---|
| `bench_PingPong` | ten agents that write to each other without a pause |
| `bench_PingPongPairs` | 500 pairs, 100 messages each: the variant of the ActressMAS article |
| `bench_Skynet` | a tree of 10 000 agents that add up their numbers |
| `bench_SkynetNumeric` | the same with 20 000 agents and numbers instead of texts |
| `bench_Wsg` | wolves, sheep and grass, of Antelmi et al. (2023) |
| `bench_Flockers` | birds that fly together, of the same article |
| `bench_WsgGrid`, `bench_FlockersGrid` | the same two models, written with the grid of the framework |
| `bench_Plane` | birds in a plane, each one looking at those around it |
| `bench_Churn` | agents added and removed at every turn |
| `bench_Turns` | one kind of work per run: light or uneven agents, perception, random agents, births, broadcast, lists, structures, shared value, stops, search by name, looking at the others or watching them |
| `bench_Transport` | round trips between two environments, through each transport, in one process or two |
| `bench_Envelope` | one envelope written and read by each codec |

With `-DCAM_MIMALLOC=ON`, they run on [mimalloc](../../allocator/README.md).

The options of each one are at the top of its file; `--csv` prints a line per trial.

## The tests

| Test | What it checks |
|---|---|
| `perf.smoke.*` | each program runs and gives the right result; it measures nothing |
| `perf.scaling.Churn`, `perf.scaling.Plane` | four times more agents do not cost much more than four times the time |
| `perf.vs_csharp.*` | the C++ is faster than the C#, on the same machine |
| `perf.compare.*` | the tool that compares them, on made-up references (`fixtures/`) |

## Against the C#

`perf.vs_csharp.*` runs each C++ program ten times and compares its median to that of the C#, measured before on the same
machine. Without that reference, these tests are skipped.

``` bash
Examples/tests/tools/csharp-ref/csharp-ref.sh <work folder> benchref
CAM_BENCH_REFERENCE=<work folder>/logs/bench-reference-net10.txt tests/run.sh --linux bench perf
```

- Both run in containers of the same Podman machine. The CI does the same on one of its machines, every Tuesday
  ([`bench.yml`](../../.github/workflows/bench.yml)).
- The first run of each program warms up and is dropped. `CAM_BENCH_RUNS` changes the number of runs,
  `CAM_BENCH_MIN_SPEEDUP` how much faster the C++ must be.
- **On a busy machine, measure both again** before you call it a regression.

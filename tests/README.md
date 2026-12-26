# The tests

``` bash
tests/run.sh --quick          # a few seconds, builds nothing: before each commit
tests/run.sh                  # builds the debug preset, runs every test, then clippy and clang-tidy
tests/run.sh asan unit iso    # some types only, on another preset
ctest --preset debug-unit     # one type, on a preset already built
```

Under Windows: `tests\run.ps1`. The presets are in [docs/BUILDING.md](../docs/BUILDING.md#the-presets).

## The types

One folder and one CTest label per type; a test is named `<type>.<name>`.

| Folder | Label | What it checks |
|---|---|---|
| [`unit/`](unit/README.md) | `unit` | each piece of the library, alone |
| [`integration/`](integration/README.md) | `integration` | several environments, in one process or two |
| [`../transports/tests/network/`](../transports/tests/network/README.md) | `network` | the transports and the MQTT adapter, over a real network |
| [`characterization/`](characterization/README.md) | `characterization` | the known defects, and those that were fixed |
| [`../Examples/tests/iso/`](../Examples/tests/iso/README.md) | `iso` | the same behaviour as ActressMAS in C# |
| [`../Examples/tests/examples/`](../Examples/tests/examples/README.md) | `examples` | the examples run, and show what they should |
| [`rust/`](rust/README.md) | `rust` | the Rust tools, against a C++ program |
| [`bench/`](bench/README.md) | `perf` | the benchmarks: once to check them, or against the C# |
| [`support/`](support/README.md) | `structure` | the repository itself: its boundaries, its headers, its documentation |

[`tools/`](tools/README.md) holds the coverage, clang-tidy and the mutations. What a test checks in detail is written at
the top of its file.

## The rules

- A behaviour comes with its test, in the same change. A problem fixed keeps the test that reproduces it.
- **No assertion inside an agent**: agents record what happens, and the test checks after `start()`. An exception in an
  agent would stop the simulation.
- No warning, no report of a sanitizer.
- A test that opens sockets takes its ports from 17400 to 17599, a range per program, so that all can run at once.
- A test without what it needs (a broker, Zenoh, Python) is skipped, never passed. **Read the skipped tests before you
  call a run complete.**
- A test that passes on a regular expression goes through `support/run_checked.cmake`: CTest would ignore its exit code.

## What `run.sh` can do

| Command | What it does |
|---|---|
| `tests/run.sh [preset] [type...]` | configures, builds and tests; warnings are errors |
| `tests/run.sh --linux [--compiler gcc\|clang] [preset] [type...]` | the same in a Linux container (Podman), in `build/linux-<compiler>-<preset>` |
| `cmake --workflow --preset <preset>` or `<type>` | the same with CMake alone |

Eight tests run at once; one at a time under a sanitizer, whose timings are fragile.

| Variable | What it gives |
|---|---|
| `CAM_MQTT_HOST`, `CAM_MQTT_PORT` | the MQTT broker; [the others](../transports/tests/network/README.md) are for TLS and the reconnections |
| `CAM_BENCH_REFERENCE` | the speed of the C# on this machine ([`bench/`](bench/README.md)) |
| `CAM_TEST_OPENSSL_ROOTS` | the versions of OpenSSL to build against, separated as in `PATH` |
| `CAM_SEED` | another seed for the comparison with the C# |
| `CAM_WRITE_VECTORS=1` | writes again the vectors of the codecs |
| `CAM_BUILD_PREFIX` | a prefix for the build folders |

## The mutations

`mutations.toml` lists lines to break on purpose; a test must fail each time. Run them at each milestone:

``` bash
python3 -I tests/tools/mutate.py --work <new folder> . tests/mutations.toml
```

It works on a copy, never here, and says `CAUGHT` or `MISSED` for each. A mutation missed is a missing test. `--quick` only
checks that each one still applies to the code.

## What the CI runs

At every push ([`tests.yml`](../.github/workflows/tests.yml)), warnings as errors:

| Job | What it runs |
|---|---|
| Quick gate, clang-tidy, reference | `run.sh --quick`; clang-tidy; Doxygen without a warning |
| macOS | the `core` preset, every type, the Rust tools; then the library for iOS |
| Linux, x86-64 and arm64 | the `core` preset, every type, with gcc and clang, Debug and Release; once more with mimalloc, `unit` and `perf` |
| Linux, sanitizers | the `asan` and `tsan` presets, without MQTT nor Zenoh |
| Linux, MQTT | everything but Zenoh, with a Mosquitto broker, TLS included |
| Linux, Zenoh | everything but MQTT, in `debug` and `tsan` |
| Rust tools | clippy and the `rust` tests, under Linux and Windows |
| Windows | `unit`, `integration`, `iso`, `structure`; two examples over the DLL (`Hello`, `Messages`); the same code under AddressSanitizer |
| Android | the libraries compile |

Two more: the speed against the C# every Tuesday ([`bench.yml`](../.github/workflows/bench.yml)), and the known
vulnerabilities of the Rust crates every Monday ([`audit.yml`](../.github/workflows/audit.yml)).
[`reference.yml`](../.github/workflows/reference.yml) publishes the reference of the API once it is checked.

A macOS job may be cancelled when no machine is free: start it again (`gh run rerun <run> --failed`).

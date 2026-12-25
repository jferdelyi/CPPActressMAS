# Tests of CPPActressMAS

One folder per type of test, one CTest label per type; every test is named `<type>.<name>`.

| Folder | Label | What it checks |
|---|---|---|
| [`unit/`](unit/README.md) | `unit` | The pieces of the library alone |
| [`integration/`](integration/README.md) | `integration` | Several environments of one process, through the loopback transport: messages, directory, migration; and of two processes of one machine (`integration.machine`), with no service |
| [`../transports/tests/network/`](../transports/tests/network/README.md) | `network`, plus `mqtt`, `zenoh` or `actressmas` | The network transports; skipped without them or without their broker. With the transports, in `transports/tests/` (also their unit tests and the REST adapter, label `rest`) |
| [`characterization/`](characterization/README.md) | `characterization` | The known defects, and the tests of the fixed ones, kept as regression tests |
| [`../Examples/tests/iso/`](../Examples/tests/iso/README.md) | `iso`, plus `stat` | The behaviour of ActressMAS v3.1 (C#): its examples ported as they are, compared with the output of the C# originals; `stat` marks the 6 tests that compare distributions of runs |
| [`../Examples/tests/examples/`](../Examples/tests/examples/README.md) | `examples` | The programs of `Examples/`, when they are built |
| [`rust/`](rust/README.md) | `rust` | The Rust tools of `tools/` against a C++ environment, through cargo; when cargo is found |
| [`bench/`](bench/README.md) | `perf` | The benchmarks, run once (`bench` preset) |
| `structure.boundaries` | `structure` | The folders of the future repositories (`transports/`, `Examples/`) see the core only through its public targets (`support/check_boundaries.cmake`) |
| `structure.text_files` | `structure` | The files that git tracks have LF line endings, only a script is executable, and the shell scripts of the tests are (`support/check_text_files.cmake`; skipped outside a git checkout) |
| `structure.test_types` | `structure` | The scripts and the presets that run the tests know every type of this table: `run.sh` all of them; `run.ps1` and the presets of `CMakePresets.json` (`type-<type>`, the workflow `<type>`, `<preset>-<type>`) all but `perf`, which the `bench` preset runs (`support/check_test_types.cmake`) |
| `structure.metrics` | `structure` | The ratchet of the repository: no code file over its ceiling (1,500 lines for a source, 2,000 for a test, a file above that has its ceiling of today), no new cycle between the modules of a graph (the C++ includes, the Rust paths `crate::`), none that grows, no more lines of the sources repeated (in a block of 6 found again elsewhere); the figures are in `metrics.txt`, and a figure that got better fails too until it comes down there (`support/check_metrics.py`; skipped without Python 3) |
| `structure.metrics_check` | `structure` | The ratchet itself, on small folders made for each case: a file at its ceiling passes, one line over or under fails, a cycle passes only when admitted whole, the repeated lines are those recorded (`support/check_metrics_test.py`; skipped without Python 3) |
| `structure.docs` | `structure` | The reference of the public headers: Doxygen without a warning, a comment on every entry, a usage (`@snippet`) for every function a program calls; what runs behind them is marked `@machinery` (`support/check_docs.py`; skipped without Doxygen 1.18.0, a job of the CI has it) |
| `structure.docs_check` | `structure` | The check of the reference itself, on small XML files with one fault each (`support/check_docs_test.py`; skipped without Python 3) |
| `structure.clang_tidy_check` | `structure` | The check of clang-tidy itself, with a false clang-tidy: nothing found passes; a finding, a header not found and a clang-tidy that stops fail, no clang-tidy 23 is not a pass, each finding is listed once, and the examples are read, not their tests (`tools/clang_tidy_test.py`; skipped on Windows or without Python 3) |
| `structure.mutations_check` | `structure` | The runner of the mutations itself, on small repositories made for each case: a mutation caught names its test, one that no test sees is missed, one that does not build proves nothing, one that does not apply is said, one that hangs is stopped, each file is put back dated after the command, the repository is never written (`tools/mutate_test.py`; skipped on Windows or without Python 3.11) |
| `structure.mutations` | `structure` | Each mutation of `mutations.toml` still applies to the code: its file is there, its line is there once, its id is unique; a change of a mutated line updates its mutation in the same commit (`tools/mutate.py --applies`, which copies and builds nothing; skipped without Python 3.11) |
| `structure.ports` | `structure` | No two files of the tests name the same port of the band 17400 to 17599, where the tests that open sockets take theirs, one range per program, so that ctest can run them at once (`support/check_ports.cmake`) |
| `structure.linux_image` | `structure` | The default image of `tests/run.sh --linux` has the window packages the examples need when they open windows by default (`CAM_EXAMPLES_GUI`), so that the default configures (`support/check_linux_image.cmake`) |
| `structure.ci_pins` | `structure` | Every action of the CI is pinned by its commit and every image a job starts by its digest: a tag can be moved by its publisher (`support/check_ci_pins.cmake`) |
| `structure.release_flags` | `structure` | The Release options of the core as CMake writes them, with the compilers of the build: no `-march=native` unless `CAM_NATIVE_ARCH` asks for it (GCC and Clang; MSVC has no such option), link-time optimization where the toolchain supports it (`support/check_release_flags.cmake`) |
| `structure.headers` | `structure` | The core is split into its public headers (`include/CPPActressMAS`) and its sources (`src/CPPActressMAS`); each header compiles alone, as a project outside CPPActressMAS includes it, a public one without the internal headers, without the transitive includes of the standard library under libc++ (`support/check_headers.cmake`, `support/header-check/`) |
| `structure.install` | `structure` | The core installed static and shared (the headers of `include/CPPActressMAS`, no other), found by `find_package`, then added as a subproject; a program built against it each time, and an include other than `<CPPActressMAS/…>`, or of an internal header, refused (`support/check_install.cmake`, `support/install-consumer/`) |
| `structure.openssl` | `structure` | With the MQTT transport: it builds against each OpenSSL that `CAM_TEST_OPENSSL_ROOTS` names in the environment (separated as in `PATH`, for example OpenSSL 3 and 4), the example `AdapterMqtt` built each time, warnings as errors, from the sources of libmosquitto and cJSON already fetched (`support/check_openssl.cmake`; skipped without the variable) |

[`tools/`](tools/README.md) measures the coverage of the library by the tests (the tools that produce the C# oracles and
vectors are in [`Examples/tests/`](../Examples/tests/README.md)); [`support/`](support/README.md) holds what the types
share.

**Rules of the suite.**
- A behaviour comes with its test, in the same change.
- Every problem found and fixed keeps a test that reproduces it, as a regression test.
- No assertion inside an agent: agents record, the test checks after `start()`.
- A build has no warning (`-Wall -Wextra -Wpedantic`, `/W4` under MSVC), and no test leaves a sanitizer report: `run.sh`,
  `run.ps1` and every job of the continuous integration treat a warning as an error (`CMAKE_COMPILE_WARNING_AS_ERROR`).
- A test that passes on a regular expression runs its program behind `support/run_checked.cmake` (`CAM_RUN_CHECKED`):
  CTest ignores the exit code of such a test, the script reports an error exit code and the test fails on it.

## Running the tests by hand

The presets need CMake 3.25 or later.

| Command | What it does |
|---|---|
| `cmake --workflow --preset debug` | Configures, builds and runs every test of a preset: `debug`, `release`, `core` (no network transport), `asan` (AddressSanitizer and UBSan, which stops the program at its first report), `tsan` (ThreadSanitizer), `coverage`, `bench`, `msvc` (Windows), `msvc-asan` (Windows, AddressSanitizer); `ios` and `android` configure and build the library only, without tests (Xcode for `ios`, the Android NDK of `ANDROID_NDK_HOME` for `android`) |
| `cmake --workflow --preset iso` | The same for one type, on `debug`: `unit`, `integration`, `network`, `characterization`, `iso`, `examples`, `rust`, `structure` |
| `ctest --preset asan-iso` | One type on a preset already built: `<preset>-<type>` for `debug`, `release`, `core`, `asan`, `tsan`, `msvc` (no `examples` for `msvc`) |
| `tests/run.sh [preset] [type...]` | macOS and Linux: configures, builds and runs the types given (all of them by default); without any type, the `debug` preset ends with clippy on `tools/` and clang-tidy 23 on the library, the transports and the examples, each PASS, FAIL or NOT RUN when it is not installed |
| `tests/run.sh --quick` | macOS and Linux, in a few seconds and without a build: the checks of the structure that build nothing (line endings and modes, types of tests, ports, pins of the CI, the ratchet of `metrics.txt`, the mutations of `mutations.toml` (each still applies), the format of the C++ by clang-format 23.1.4 and of the Rust by rustfmt), one line `PASS`, `FAIL` or `NOT RUN` each; it fails if one fails. To run before each commit |
| `tests/run.sh --linux [--compiler gcc\|clang] [preset] [type...]` | The same in a Linux container of the Podman machine, in `build/linux-<compiler>-<preset>`, the Rust tools in `build/linux-<compiler>-cargo-target` |
| `tests\run.ps1 [-Preset msvc\|msvc-asan] [-Configuration Debug] [type...]` | Windows (MSVC, `msvc` preset, or `msvc-asan` under AddressSanitizer: the script puts the ASan runtime of MSVC on the `PATH`). Outside a developer environment of Visual Studio, the script opens that of the latest Visual Studio (`Launch-VsDevShell.ps1`), where the structure tests find MSVC for Ninja |

The build folders are `build/<preset>`; `CAM_BUILD_PREFIX` in the environment puts a prefix before the preset name
(`tests/run.sh --linux` uses it). The Rust tools are built once for all the presets, in `tools/target`. The test
presets run 8 tests at once, except `asan`, `tsan` and `msvc-asan`, whose timings are fragile: they run one test at a
time (`-j` overrides both).

The mutations (`mutations.toml`), at each milestone: each one breaks a line of the code on purpose, and the test it
names must fail on it. `python3 -I tests/tools/mutate.py --work <new folder> . tests/mutations.toml` copies the
repository into that folder, outside the repository, and runs each mutation there with its test command, which builds
the `core` preset (one build folder for all): one line `CAUGHT`, `MISSED`, `NO TEST FAILED` (the mutated code did not
build), `NOT APPLIED` or `TIMEOUT` each, then the share caught; it exits 0 when every one is caught (`--only <ids>` for
some). A mutation missed gets its test, shown red on it with `--only`.

Coverage of the library (Clang): `cmake --workflow --preset coverage` writes one profile per process into
`build/coverage/profiles/`, then `tests/tools/coverage.sh` merges them and reports the coverage of `CPPActressMAS/`
(`--functions` for one line per function).

Environment variables read by the tests:
- `CAM_MQTT_HOST`, `CAM_MQTT_PORT`, `CAM_MQTT_BROKER_CONTROL`: the MQTT broker of `network.mqtt`, which skips without them,
  on every platform (so the MQTT transport is covered only with a broker).
- `CAM_MQTT_TLS_PORT`, `CAM_MQTT_CA_FILE`, `CAM_MQTT_OTHER_CA_FILE`: the listener of that broker for MQTTS, the
  authority that signed it and another one (`tools/mqtt-tls-certificates.sh`); the TLS cases of `network.mqtt` skip
  without them.
- `CAM_LOCAL_DIR`: the rendezvous folder of the loopback of the machine. CTest gives each test its own (`/tmp/cam-tests-<user>/<hash>`, `cam_isolate_machine_bus` in `support/CamTests.cmake`): the tests run at once and would otherwise meet in the namespace `default`.
- `CAM_SEED`: the base of the seeds of the oracle tests (0 by default, as their oracles; see `Examples/tests/iso/README.md`).
- `CAM_WRITE_VECTORS=1`: writes the binary vectors of the envelope codecs again (`unit/vectors/`).
- `CAM_BENCH_REFERENCE`, `CAM_BENCH_RUNS`: the C# reference of the machine and the number of runs of the
  `perf.vs_csharp` tests (`bench/README.md`).

## Platforms

- **macOS** (Apple clang): every preset.
- **Linux** (gcc and clang): every preset; `tests/run.sh --linux` runs them in a container.
- **Windows** (MSVC): the `msvc` preset, the core with the ActressMAS transport and the REST adapter, without the MQTT
  and Zenoh transports, and `msvc-asan`, the same under AddressSanitizer (MSVC has neither UBSan nor TSan); the loopback
  of the machine uses `AF_UNIX` sockets (Windows 10 version 1803 or later).

## Continuous integration

`.github/workflows/tests.yml` runs at every push and pull request, without the MQTT and Zenoh transports but in two
Linux jobs: one builds the network transports but Zenoh and runs the MQTT tests against a broker, the other builds the
Zenoh transport from the release archives of Eclipse and runs its tests. The `core` preset builds the core alone; the
sanitizer and Windows presets add the ActressMAS transport and the REST adapter, which need no system library, and the
iOS and Android presets the ActressMAS transport. The Linux jobs that build the examples install the development
packages of X11 and OpenGL, which the examples with a window need (raylib); the job of the Rust tools, which builds
the hosts alone, goes without them (`CAM_EXAMPLES_GUI=OFF`):

| Job | Configuration | Tests |
|---|---|---|
| macOS | one runner: Rust 1.100 and clippy on `tools/`, Apple clang, `core` preset (Debug), then the library for iOS (`ios` preset, arm64) | every type, `rust` among them; nothing runs for iOS |
| Linux | gcc and clang, Debug and Release, warnings as errors | every type |
| Linux sanitizers | gcc, `asan` and `tsan` presets without MQTT and Zenoh | every type |
| Linux MQTT | gcc, `debug` preset without Zenoh: the MQTT transport and its adapter (libmosquitto and cJSON fetched by CMake, the OpenSSL of the system), the ActressMAS transport and the REST adapter, warnings as errors; a Mosquitto 2.1.2 broker in a container (`CAM_MQTT_HOST`, `CAM_MQTT_PORT`), stopped and started again by the reconnection case (`CAM_MQTT_BROKER_CONTROL`), with a listener over TLS (`CAM_MQTT_TLS_PORT`, certificates of `tools/mqtt-tls-certificates.sh`) | every type but `rust` (the jobs of the Rust tools run it), then `rust.cam.mqtt` (Rust 1.100), which no job of the Rust tools can run; `structure.openssl` against the OpenSSL of the system (`CAM_TEST_OPENSSL_ROOTS=/usr`) |
| Linux Zenoh | gcc, `debug` and `tsan` presets without MQTT: the Zenoh transport from the zenoh-c and zenoh-cpp 1.7.1 release archives (x86-64 Linux, SHA-256 pinned in the workflow, unpacked into one prefix, `CMAKE_PREFIX_PATH`), zenoh-c linked as a shared library, the ActressMAS transport and the REST adapter, warnings as errors | every type but `rust`, then `rust.cam.zenoh` (Rust 1.100); under TSan, the suppressions of `support/tsan_suppressions.txt` |
| Windows | MSVC, `msvc` preset (Debug); then the core as a DLL with the examples, and the transport benchmark (Release) | `unit`, `integration` (the loopback of the machine across two processes included), `iso` and `structure`; two examples over the DLL (`Hello`, `MultipleMessages`); `bench_Transport` once, short and untimed, across two processes |
| Windows sanitizer | MSVC, `msvc-asan` preset (Debug, AddressSanitizer) | `unit`, `integration` (the code proper to Windows; `iso` runs under ASan on Linux) and `characterization` (its probe `heap_overflow` checks that this AddressSanitizer reports) |
| Rust tools | Linux and Windows (macOS: in its job above), Rust 1.100: clippy on `tools/`, then the `core` preset (`msvc` under Windows) with the C++ hosts | `rust`: `cam`, `cam-console` (its window driven without a screen), `cam-protocol` and `cam-wanderers` |
| Android | NDK clang, arm64-v8a, `android` preset, warnings as errors | none: the libraries only |

The macOS arm64 runners are scarce: a job that waits for one may be given none, and is then cancelled (GitHub says the
job was not acquired by a runner). Such a job is rerun once (`gh run rerun <run> --failed`); when it is cancelled
again, the same configuration is run on a Mac (`tests/run.sh core`) before the change is called tested on macOS.

`.github/workflows/bench.yml`, every Tuesday and by hand, measures the C# benchmarks on a Linux runner, then runs the
`perf` tests of the C++ against them on the same runner (`bench/README.md`).

`.github/workflows/audit.yml`, every Monday, at each push that changes `tools/Cargo.lock` and by hand, audits the Rust
crates of `tools/` against the RustSec advisory database (`cargo audit`, pinned version): a crate with a known
vulnerability fails it, but `rustls-webpki` 0.102.8, which `rumqttc` uses as an error type only (its five advisories
are named in the workflow).

## Windows

Windows has not been tested by hand yet. Prerequisites:
- Visual Studio 2022 (MSVC 19.3x, C++20) and CMake 3.22 or later (3.25 for the presets and `tests\run.ps1`).
- For the MQTT transport: vcpkg, with `openssl` and `pthreads` (libmosquitto needs pthreads4w for its threads), and
  access to GitHub at the first configuration, which downloads libmosquitto (about 2 MB;
  `-DFETCHCONTENT_SOURCE_DIR_LIBMOSQUITTO=<folder>` points to a local copy).
- For the Zenoh transport: the zenoh-c and zenoh-cpp 1.7.1 release archives
  (`zenoh-c-1.7.1-x86_64-pc-windows-msvc-standalone.zip`, `zenoh-cpp-1.7.1-standalone.zip`), unpacked into one prefix.

The third-party libraries are git submodules (`ThirdParty/`). If a clone fails on a long path, run
`git config --global core.longpaths true` and clone again.

```powershell
git submodule update --init --depth 1

# Static library and tests, Debug, without the MQTT and Zenoh transports (the msvc preset; start here)
tests\run.ps1

# With the MQTT transport
vcpkg install openssl pthreads --triplet x64-windows
cmake -S . -B build\msvc -DBUILD_SHARED_LIBS=OFF -DCAM_TRANSPORT_MQTT=ON ^
  -DCMAKE_TOOLCHAIN_FILE=%VCPKG_ROOT%\scripts\buildsystems\vcpkg.cmake -DVCPKG_TARGET_TRIPLET=x64-windows
cmake --build build\msvc --config Debug
ctest --test-dir build\msvc -C Debug --output-on-failure

# With the Zenoh transport, add to the configuration:
#   -DCAM_TRANSPORT_ZENOH=ON -Dzenohc_DIR=<prefix>\lib\cmake\zenohc -Dzenohcxx_DIR=<prefix>\lib\cmake\zenohcxx
```

Notes:
- The core is one library, static or shared (`BUILD_SHARED_LIBS`); as a DLL, it exports all its functions
  (`WINDOWS_EXPORT_ALL_SYMBOLS`). The `msvc` preset builds it static (`-DBUILD_SHARED_LIBS=OFF`) and leaves out the
  examples (`BUILD_EXAMPLES=OFF`); the continuous integration builds the DLL and the examples in a step of their own,
  and runs two of them.
- The Visual Studio generator is multi-configuration: `CMAKE_BUILD_TYPE` is empty, so give `--config` to the build
  and `-C` to CTest. The `asan`, `tsan`, `coverage` and `bench` presets pass GCC and Clang options: they do not apply
  to MSVC. Under MSVC, `msvc-asan` adds `/fsanitize=address` and leaves out what AddressSanitizer refuses (`/RTC1`,
  incremental linking).
- The crash probes of `characterization/` have a verdict under a sanitizer only; without one, only the probes that
  must run to completion and the value cases of `known_defects.cpp` run.
- The tests that open TCP sockets on 127.0.0.1 take their ports from 17400 to 17599, one range per program, so that
  ctest can run them at once: 17410 to 17419 the transport benchmark, 17440 to 17489 the network tests of the
  transports, 17490 to 17499 the tests of the wanderers, 17500 to 17529 the tests of the Rust tools. `structure.ports` fails
  when one port appears in two files of the tests.
- `network.zenoh` uses no multicast: the Windows firewall may ask for permission at the first run; `-LE network` keeps
  a run off the network. Zenoh is linked dynamically on Windows: `zenohc.dll` must be next to the executable or in the
  `PATH`.
- `network.mqtt` skips (exit code 77) without `CAM_MQTT_HOST` and `CAM_MQTT_PORT`. Its reconnection case calls the
  script named by `CAM_MQTT_BROKER_CONTROL` with `stop` and `start`: give a `.cmd` that does so, or leave the variable
  empty to skip that case. Every test of the broker takes the CTest lock `mqtt-broker`: none runs while it is stopped.

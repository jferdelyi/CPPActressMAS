# Tools of the tests

Not a type of test: the tools of the tests of the core. The tools that produce the references of the C# (oracles,
vectors) are with the examples, in [`Examples/tests/tools/`](../../Examples/tests/README.md).

| Folder | Role |
|---|---|
| `coverage.sh` | Merges the profiles of the `coverage` preset and reports the coverage of the library by the tests (`cmake --workflow --preset coverage`, then `tests/tools/coverage.sh`; `--functions` for one line per function). |
| `clang-tidy.sh` | Runs clang-tidy (`.clang-tidy`, version 23.1.4 in the CI) on each source file of the library, of the transports and of the examples that a configured build compiles, then lists the findings and their count by check (`tests/tools/clang-tidy.sh [build folder]`, `build/debug` by default; the full output in `clang-tidy.log` of the build folder): it fails when there is one, and when clang-tidy itself fails. Its test: `clang_tidy_test.py`. Under macOS, the clang-tidy of LLVM does not read every header of the SDK of Apple: the CI runs it under Linux |
| `mutate.py` | Runs the mutations of `tests/mutations.toml` on a copy of the repository, in a new folder outside it: each changes one exact text of one file and runs its test command; caught when a test fails by name (`python3 -I tests/tools/mutate.py --work <new folder> . tests/mutations.toml`, `--only <ids>` for some; `--applies` checks only that each mutation still applies). Its test: `mutate_test.py` |
| `mqtt-tls-certificates.sh` | Makes the certificates of an MQTT broker over TLS in a folder (`tests/tools/mqtt-tls-certificates.sh <folder>`): an authority, the certificate of the broker it signs (for 127.0.0.1 and localhost) and its key, and another authority, which a client must refuse. Valid two days, made again at each start of the broker of the CI; nothing is committed. |

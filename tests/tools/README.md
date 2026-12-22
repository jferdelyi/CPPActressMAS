# Tools of the tests

Not a type of test: the tools of the tests of the core. The tools that produce the references of the C# (oracles,
vectors) are with the examples, in [`Examples/tests/tools/`](../../Examples/tests/README.md).

| Folder | Role |
|---|---|
| `coverage.sh` | Merges the profiles of the `coverage` preset and reports the coverage of the library by the tests (`cmake --workflow --preset coverage`, then `tests/tools/coverage.sh`; `--functions` for one line per function). |
| `clang-tidy.sh` | Runs clang-tidy (`.clang-tidy`, version 23.1.4 in the CI) on each source file of the library and of the transports that a configured build compiles, then lists the findings and their count by check (`tests/tools/clang-tidy.sh [build folder]`, `build/debug` by default; the full output in `clang-tidy.log` of the build folder): it fails on none. Under macOS, the clang-tidy of LLVM does not read every header of the SDK of Apple: the CI runs it under Linux |
| `mqtt-tls-certificates.sh` | Makes the certificates of an MQTT broker over TLS in a folder (`tests/tools/mqtt-tls-certificates.sh <folder>`): an authority, the certificate of the broker it signs (for 127.0.0.1 and localhost) and its key, and another authority, which a client must refuse. Valid two days, made again at each start of the broker of the CI; nothing is committed. |

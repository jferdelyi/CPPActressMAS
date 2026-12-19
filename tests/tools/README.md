# Tools of the tests

Not a type of test: the tools of the tests of the core. The tools that produce the references of the C# (oracles,
vectors) are with the examples, in [`Examples/tests/tools/`](../../Examples/tests/README.md).

| Folder | Role |
|---|---|
| `coverage.sh` | Merges the profiles of the `coverage` preset and reports the coverage of the library by the tests (`cmake --workflow --preset coverage`, then `tests/tools/coverage.sh`; `--functions` for one line per function). |
| `mqtt-tls-certificates.sh` | Makes the certificates of an MQTT broker over TLS in a folder (`tests/tools/mqtt-tls-certificates.sh <folder>`): an authority, the certificate of the broker it signs (for 127.0.0.1 and localhost) and its key, and another authority, which a client must refuse. Valid two days, made again at each start of the broker of the CI; nothing is committed. |

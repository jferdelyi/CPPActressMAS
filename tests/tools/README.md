# Tools of the tests

Not a type of test: the tools of the tests of the core. The tools that produce the references of the C# (oracles,
vectors) are with the examples, in [`Examples/tests/tools/`](../../Examples/tests/README.md).

| Folder | Role |
|---|---|
| `coverage.sh` | Merges the profiles of the `coverage` preset and reports the coverage of the library by the tests (`cmake --workflow --preset coverage`, then `tests/tools/coverage.sh`; `--functions` for one line per function). |

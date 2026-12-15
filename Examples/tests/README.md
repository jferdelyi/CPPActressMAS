# Tests of the examples

The tests of the examples and of the behaviour of ActressMAS v3.1 (C#), with the tools that produce the references of
the C#. Built with the tests of the project (`CAM_BUILD_TESTS`), with the labels of the tests of the core; the `iso`
tests are built even without the programs of the examples (`BUILD_EXAMPLES=OFF`, as under MSVC).

This folder is meant to go with the examples into a repository of their own: its CMake files see the core only through
its targets (`CPPActressMAS::CPPActressMAS`, `CPPActressMAS::test_support`) and the helpers of the tests (`tests/support/CamTests.cmake`
of the core), which the test `structure.boundaries` checks. In its files, a path is written from `Examples/`, the root
of that repository (`tests/iso/DotNet.hpp`); a command is written to run from the root of this repository, where
`build/` is.

| Folder | Label | Role |
|---|---|---|
| [`iso/`](iso/README.md) | `iso`, plus `stat` | The examples of the C# ported as they are, their bugs included, compared with the output of the C# originals (oracles) |
| [`examples/`](examples/README.md) | `examples` | The programs of `Examples/`, when they are built |

## Tools

Not a type of test: they produce the references of the C#, versioned, so that the C++ tests never run .NET.

| Tool | Role |
|---|---|
| [`tools/csharp-ref/`](tools/csharp-ref/README.md) | Builds and runs ActressMAS v3.1 (C#) in a .NET container: the oracles of `iso/`, the vectors of `iso/vectors` and of the core (`tests/unit/vectors/rng`), and the C# side of the benchmarks of the core (`tests/bench`). The C++ tests never run .NET: what it produces is versioned. |
| `tools/iso-mutate.py` | Measures how strong the rules of `iso/` are: the outputs of a test run with `CAM_ISO_SAVE=<folder>` are altered line by line, and each alteration that still passes is reported (a blind spot of a rule, or a legitimate variation of a parallel example). A few minutes for the whole collection: run by hand when a rule is written or changed (`iso/README.md`). |

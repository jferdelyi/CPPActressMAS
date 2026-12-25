# The same behaviour as the C#

The 33 examples of ActressMAS v3.1 that run agents are ported line by line, their bugs included. The output of each port is
then compared with the output of the C# original, kept here: the tests never run .NET.

``` bash
ctest --preset debug-iso
ctest --preset debug -R iso.BDI --output-on-failure
```

These programs are not the examples of the library: [`Examples/`](../../README.md) shows how to use it at its best.

| Path | What it holds |
|---|---|
| `ports/<Project>.cpp` | the port of one C# example: same agents, same names, same texts |
| `oracles/<Name>.txt` | the output of the C# original; its first lines say how it was made |
| `oracles/seed42/`, `oracles/seed7/` | the same with two other seeds: a port fitted to one seed fails them |
| `rules/<Name>.rules` | what must be the same in both outputs |
| `iso_check.cpp` | compares two outputs; the grammar of the rules is at its top |
| `distributions/`, `iso_stats.cpp` | where the C# itself varies: 30 runs of each, compared by a statistical test (label `stat`) |
| `DotNet.hpp` | what the ports need of .NET: its numbers as text, its sort, its console |
| `data/` | [two files](data/README.md) that the C# examples read |
| `gardner.cpp` | the game of life against the patterns that Gardner published in 1970 |
| `fixtures/`, `vectors/` | the tests of the tools themselves |

## What is compared

An output is compared by its facts, never character by character.

| Example | Comparison |
|---|---|
| in sequence | every line, in order |
| in parallel | what does not depend on the threads: the lines of each agent, the counts, the sums |
| in sequence, in a random order | the first turns line by line, then counts and bounds |

- **A duration is never compared**: only that it is printed, and in which form.
- **Published values are checked on both sides**, such as the Clarke taxes of `MechanismDesign`.
- **A variant** changes one line of the C# original. The sequential variant of a parallel example (`ShapleySeq`) can be
  compared line by line.
- **The random numbers are the same on both sides**: each generator takes its seed from the place that creates it.
  `CAM_SEED` changes them all.
- **A known difference is named in its rule**, column by column; any other one fails. No rule needs it today.
- **`RemoteMessages.actressmas`** runs over the protocol of the C# server. That server may swap two messages, so a second
  test swaps them on purpose.

The ports are built with `-ffp-contract=off`: their arithmetic rounds as the C# does.

## Add an example

1. Produce its oracle with [`csharp-ref`](../tools/csharp-ref/README.md), and copy it to `oracles/`.
2. Write the port in `ports/`, and its rules in `rules/`.
3. Declare it in `CMakeLists.txt`: `cam_add_iso(<Project>)`.
4. **Check that the rules see something**: this alters the output line by line, and lists what still passes.

``` bash
CAM_ISO_SAVE=<folder> ctest --preset debug-iso
python3 -I Examples/tests/tools/iso-mutate.py build/debug/Examples/tests/iso/cam_iso_check Examples/tests/iso <folder>
```

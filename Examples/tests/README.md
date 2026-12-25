# The tests of the examples

| Folder | Label | What it checks |
|---|---|---|
| [`examples/`](examples/README.md) | `examples` | the programs of `Examples/` run and show what they should |
| [`iso/`](iso/README.md) | `iso` | the library behaves as ActressMAS v3.1: its C# examples, ported line by line, give the same output |

``` bash
ctest --preset debug-examples
ctest --preset debug-iso
```

## Tools

They produce or test the references of the C#. The C++ tests never run .NET: what the tools produce is in git.

| Tool | What it does |
|---|---|
| [`tools/csharp-ref/`](tools/csharp-ref/README.md) | runs ActressMAS in a .NET container, and keeps its output |
| `tools/iso-mutate.py` | alters the outputs, line by line, and lists the alterations that the rules of `iso/` do not see |

This folder sees the core as an outside project would: through its targets, never by a path. In its files, a path is
written from `Examples/`; a command runs from the root of the repository.

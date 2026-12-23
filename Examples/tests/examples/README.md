# Tests of the examples

The programs of `Examples/`, when they are built (`BUILD_EXAMPLES=ON`; label `examples`, tests `examples.<name>`). They
check that an example runs and shows what it is meant to show; the behaviour of the C# is checked by `iso/`.

- **Approval** (`approve.cpp`, `expected/`): `cam_approve` runs a deterministic example, normalises its output (UUIDs
  and agent identifiers, durations, an optional sort of the lines) and compares it with `expected/<example>.txt`,
  which pins the current C++ behaviour. `--update` writes the expected file again.
- **Agents of the examples with a window** (`<example>.cpp`): a doctest program runs the agents of the example without
  their window, so with no display, and checks known cases.
- **Features of the C++ port** (`Examples/Features`): the examples without a C# original run and report what they
  measure or show.

``` bash
ctest --preset debug-examples
```

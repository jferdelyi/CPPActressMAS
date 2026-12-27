# Contributing to CPPActressMAS

These rules hold for every change, by hand or generated. The rules of the tests are in
[`tests/README.md`](tests/README.md); this file does not repeat them.

## Vocabulary

- **Environment**: what runs the agents of a process and carries their messages (`cam::Environment`).
- **Agent**: what an environment runs, turn by turn; it never touches another agent, it sends it a message.
- **Turn boundary**: between two turns of a simulation, never during one. Moves and arrivals happen there.
- **Transport**: what carries the messages between environments (loopback, in memory, MQTT, Zenoh, ActressMAS).
- **Reference**: ActressMAS v3.1 in C#. Same final behaviour and same logic, library and examples; a divergence is
  written down, never silent.

## The gate

Before a commit:

```sh
tests/run.sh --quick      # builds nothing: line endings and modes, READMEs, test types, ports, the ratchet, the commits, the format
tests/run.sh              # the debug preset: build, every test, then clippy and clang-tidy
```

The concurrent code also passes under ThreadSanitizer (`tests/run.sh tsan`), the rest under AddressSanitizer and
UBSan (`tests/run.sh asan`). The continuous integration replays the whole gate on macOS, Linux and Windows; a change
is done when it is green.

## The ratchet

`tests/metrics.txt` records the figures of today: the size of each code file (1,500 lines for a source, 2,000 for a
test), the cycles between modules (C++ includes, Rust paths `crate::`) and the repeated lines of the sources (in a
block of 6 lines found again elsewhere). The test `structure.metrics` fails both ways:

- a figure gets worse (a file over its ceiling, a new cycle, a cycle that grows, lines repeated): split the file,
  break the cycle by moving what both sides use into a module that depends on neither, or share what is repeated;
- a figure gets better without being recorded: lower it in `metrics.txt` in the same change.

A figure goes up only by a decision written in `metrics.txt` with its reason.

## Tests

- A behaviour comes with its test, in the same change; a fix keeps the test that reproduces it.
- A new test is shown red on the old code before it counts (the former version of the file, or a deliberate break
  of the body).
- One folder and one CTest label per type of test; a new test goes into the type that matches what it checks.
- An expectation is never changed to make a test pass, and a failing test is never removed or disabled: it is
  reported.

Before a milestone, the mutations of `tests/mutations.toml` (three or more on each of the files changed most) are
applied one at a time by `tests/tools/mutate.py`, and each must make a test fail (`tests/README.md`). A mutation that
survives is a missing test, written before the milestone closes; one that no test can see, because it changes nothing
observable, is retired with its reason in the list. A change of a mutated line updates its mutation in the same
commit: the gate fails when one no longer applies. A fix of a behaviour also adds the mutation that brings the bug
back; a fix of form does not. When no mutation can, the message of the commit says why.

## The commits

The title starts with one tag: `[FCT]` a feature, `[FIX]` or `[BUG]` a correction, `[QA]` quality and documentation,
`[WIP]` work in progress. The gate reads each commit made after the one `practices.toml` names:

| A commit that | Must also change |
|---|---|
| adds a feature to the code, `[FCT]` | a test |
| corrects the code, `[FIX]` or `[BUG]` | a test, and `tests/mutations.toml` |
| removes or skips a test | nothing, but its message says why |

An exception is a line of the message, with its reason: `No-test: …`, `No-mutation: …` or `Tests-removed: …`. In a test,
a draw without a seed carries the comment `unseeded: …`, with its reason too.

To be told before the commit exists, write this in `.git/hooks/commit-msg` and make the file executable:

```sh
#!/bin/sh
cd "$(git rev-parse --show-toplevel)" || exit 1
exec python3 -I tests/tools/practices/practices.py . practices.toml --message "$1" >&2
```

## What the gate does not check

Green means that these checks passed, not that everything works. Known to be outside them:

- The MQTT tests are skipped without a broker, the Zenoh tests without Zenoh, and some structure tests without
  Python 3.11 or Doxygen 1.18.0: read the skipped tests before calling a run complete.
- clang-tidy reads the library, the transports and the examples, not the tests.
- The gate checks that each mutation still applies, not that a test catches it: that is run at each milestone.
- The speed: the CI compares the C++ with the C# every Tuesday, not at each push, and on a shared machine.
- The iOS and Android libraries are built, never run.
- ThreadSanitizer does not see inside the libraries it did not build, zenoh-c first.

A known defect is a characterization test marked with its expected failures (`tests/characterization/`); a green run
with such a test still has the defect.

## Warnings and format

- No warning in the code of the repository, on any compiler: `-Wall -Wextra -Wpedantic -Wshadow` (for gcc,
  `-Wshadow=local`), `/W4` under MSVC, warnings as errors in every job. No `-w`, no `-Wno-…`, no `#pragma` that hides one.
- The C++ follows `.clang-format` (clang-format 23.1.4, the version of the CI); the Rust follows `rustfmt.toml`
  (`cargo fmt`). `tests/run.sh --quick` checks both. A formatting change goes in a commit of its own, listed in
  `.git-blame-ignore-revs`.
- The checks of `.clang-tidy` run on the library, the transports and the examples in the CI (clang-tidy 23.1.4) and at
  the end of `tests/run.sh` (any clang-tidy 23), and fail on a finding; `tests/tools/clang-tidy.sh` runs them on a
  configured build. `Examples/.clang-tidy` leaves out the few that would hide the subject of an example, with why. A
  `NOLINTNEXTLINE` names its check and its reason; an exception dropped on purpose says why in its handler
  (`// ignored: …`).

## Documentation

- A README is short: what the folder is for, how to use it, one line per file. The test `structure.readme` refuses a line
  over 300 characters, a README over 150 lines, a broken link, a main folder without a README.
- What a file does in detail is written at the top of that file; what a function does, in its header.
- A public function and a setting are on [`API.md`](API.md); the test `structure.docs` compares that page with the headers.

## Code

- Look at a neighbouring file before writing, and write like it: namespace `cam`, prefixes `m_` (member), `p_`
  (parameter), `l_` (local), `s_` (static), tabs, Doxygen comments `/** … **/` with `@param` and `@return`, short
  comments in English, one idea each.
- New code depends downward: it may call a module that does not depend on it, never one that does.
- The public headers are in `include/CPPActressMAS`, and each compiles alone; a change of the public API is named in
  the change that makes it.
- Every source file keeps the licence header of its neighbours (EPL-2.0).

## Commits

- One commit per theme; each builds and passes the tests alone.
- A short title in English, with a prefix: `[FCT]` feature, `[FIX]` local fix, `[BUG]` fix of a behaviour, `[QA]`
  quality, refactoring, documentation. One prefix per commit.

## Not to be touched

- `ThirdParty/`: the dependencies, updated only as such.
- The line endings and the modes of the files: LF everywhere, and only a script is executable.
- The licence files and the licence headers.
- The outputs of the reference (`Examples/tests/iso/oracles/`), produced by the C# originals, never by hand.

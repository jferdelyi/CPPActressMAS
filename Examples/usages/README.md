# Usages

Short usages of the functions that no example shows, one file per header of `include/CPPActressMAS/`. The reference
quotes them (`@snippet`), and they run as the test `examples.usages`: a usage that no longer compiles, or no longer gives
what it says, fails.

``` bash
cmake --build --preset debug --target cam_docs       # the reference, in build/debug/docs/html (Doxygen)
ctest --preset debug -R examples.usages              # the usages
```

A usage is a passage between two `//! [name]` lines. Read the examples first ([`../README.md`](../README.md)): they show
an idea from end to end.

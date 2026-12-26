# Another allocator

A program that creates and drops many agents spends much of its time taking and giving back memory.
[mimalloc](https://github.com/microsoft/mimalloc) does it faster. Option `CAM_MIMALLOC`, library `CPPActressMAS_mimalloc`,
under macOS and Linux.

``` cmake
set(CAM_MIMALLOC ON)   # before CPPActressMAS is added
add_subdirectory(CPPActressMAS)
target_link_libraries(my_program PRIVATE CPPActressMAS::CPPActressMAS CPPActressMAS_mimalloc)
```

- **The option alone changes no program**: only a program linked to `CPPActressMAS_mimalloc` takes its memory there.
- **It is the whole program that changes**, its other libraries included. Do not add it to a program that already has
  another allocator.
- **Not with a sanitizer, nor under Windows**: CMake refuses.
- **What it brings**: [docs/PERFORMANCE.md](../docs/PERFORMANCE.md#another-allocator). Measure your own program with and
  without it.

CMake fetches mimalloc 3.7.2 (MIT). The installed package does not hold it.

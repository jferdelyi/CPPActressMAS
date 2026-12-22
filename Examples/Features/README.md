# Examples: features of the C++ port

Examples without a C# original: what the C++ port adds, measured where it is a matter of speed.

| File | Executable | What it shows |
|---|---|---|
| `SharedText.cpp` | `SharedText` | A long text broadcast to many receivers, copied for each one as a `std::string`, shared by all of them as a `cam::Text`, with the time of each. |

For the measured benchmarks of the library (protocol, series against the C#), see `tests/bench/`.

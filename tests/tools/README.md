# The tools of the tests

The top of each script gives its options.

| Script | What it does |
|---|---|
| `coverage.sh` | which lines of the library the tests run; first `cmake --workflow --preset coverage` |
| `clang-tidy.sh` | runs clang-tidy 23 on the library, the transports and the examples of a build |
| `mutate.py` | breaks the code on purpose and checks that a test fails ([how](../README.md#the-mutations)) |
| `practices/practices.py` | checks what each commit brings ([the rules](../../CONTRIBUTING.md#the-commits)); the files beside it are its modules |
| `certificates.sh` | makes the certificates of the Zenoh and REST tests, valid two days |
| `mqtt-tls-certificates.sh` | makes the certificates of a test broker over TLS, valid two days |
| `zenoh-linux.sh` | installs Zenoh 1.7.1 on a Linux machine of the CI |

`clang_tidy_test.py`, `mutate_test.py` and `practices/practices_test.py` test the scripts themselves.

Under macOS, clang-tidy does not read every header of the system: the CI runs it under Linux.

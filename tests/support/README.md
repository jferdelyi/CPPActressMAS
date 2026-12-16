# Support of the tests

What the types of tests share; no test here. Its headers are the target `CPPActressMAS::test_support`, which the tests of every folder link (and the examples, for the .NET helpers of the harness).

| File | Role |
|---|---|
| `CamTests.cmake` | What every folder of tests shares, included by the root `CMakeLists.txt` when the tests are built: `cam_doctest_main`, `cam_add_doctest`, the TSan suppressions, `CAM_RUN_CHECKED` and `cam_fail_on_sanitizer_report`, `cam_isolate_machine_bus` |
| `doctest_main.cpp` | The `main` of every doctest program (`cam_doctest_main`) |
| `Recorder.hpp` | A thread-safe recorder: agents never assert (the checks of doctest are not made for the threads of a Parallel turn, and an exception thrown by an agent stops the simulation), they record what happens and the test checks after `start()` |
| `wait_until.hpp` | Bounded wait for a condition, for the tests that cross threads or the network |
| `Peer.hpp` | The peer of the tests across two processes (`serve`): two environments of its process on one network (or on the loopback of the machine, without a protocol), the agents both sides use (`Echo`, `Listener`, `Caller`, `Waver`); `leave_machine_bus` gives the peer a rendezvous folder of its own, so that a network test meets it only through the network; a client of the peer joins first on demand; the peer ends when the environment "parent" leaves, or when a client of the test says bye (`say_bye`: a client is never seen leaving) |
| `PeerProcess.hpp` | Another process started by a test (`popen`, `_popen` on Windows), most often the test program itself in a peer mode: its output read line by line in a thread, lines awaited with a deadline, its exit code; `kill` ends a process by its id as a crash would (not on Windows). Under Windows, the line given to `cmd.exe` goes in one more pair of quotes, which it drops. The network tests across two processes and `bench_Transport --peer` use it |
| `tcp_probe.hpp` | Bounded TCP connection attempt: the network tests skip when their broker does not answer |
| `ActressMasRelay.hpp` | A relay with the rules of the ContainerServer of ActressMAS v3.1 (C#), on 127.0.0.1: the ActressMAS transport is tested against it in the process of the test, without .NET. It keeps the order of the messages of a container, unless asked to swap them as the thread pool of the C# server may do |
| `actressmas_relay.cpp` | That relay as a program (`cam_actressmas_relay [--swap <ms>] -- <command>`, `{port}` replaced by its port): the iso tests of RemoteMessages run the port over it, in order and swapped |
| `check_boundaries.cmake` | The test `structure.boundaries` (`cmake -DCAM_ROOT=<source folder> -P check_boundaries.cmake`): a CMake file of `transports/` or `Examples/` that names `CMAKE_SOURCE_DIR`, a path of theirs that climbs out of their folder (a CMake path, or a quoted `#include` with `..`, or one that names no file beside it), or a `cmake_minimum_required`, which would reset the policies of the root `CMakeLists.txt` for its folder, fails it |
| `check_install.cmake` | The test `structure.install`: the core built static and shared in a scratch folder, installed, found by `find_package` and added as a subproject, with the program of `install-consumer/` built and run against it each time |
| `check_release_flags.cmake` | The test `structure.release_flags`: the core configured in a scratch folder, its Release command lines read through the CMake File API |
| `check_text_files.cmake` | The test `structure.text_files` (`cmake -DCAM_ROOT=<source folder> -P check_text_files.cmake`): a file stored with CRLF or mixed line endings, or an executable file that is not a script, fails it |
| `run_checked.cmake` | Runs a command (`cmake -P run_checked.cmake -- <command>`, `CAM_RUN_CHECKED`) and prints `cam: exit code <code>` when it exits with an error: CTest ignores the exit code of a test that passes on a regular expression, and such a test fails on that line |
| `tsan_suppressions.txt` | ThreadSanitizer suppressions of the races known inside the dependencies (zenoh-c, zenoh-cpp, libmosquitto), applied to the ordinary tests of a `tsan` build, never to the probes |

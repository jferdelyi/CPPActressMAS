# Building

The core needs CMake 3.22 and a C++20 compiler, nothing else. The presets need CMake 3.25; the MQTT transport, 3.24.

``` bash
git submodule update --init --depth 1   # about 20 MB; a recursive clone downloads about 180 MB
cmake --preset core
cmake --build --preset core
ctest --preset core
```

## The presets

Each one builds in `build/<preset>`. `cmake --workflow --preset <preset>` configures, builds and tests in one go.

| Preset | What it builds | What it needs |
|---|---|---|
| `core` | the core and the examples, Debug | nothing; under Linux, the headers of X11 and OpenGL |
| `debug`, `release` | everything, Debug or Release | OpenSSL 3 or 4, zenoh-c and zenoh-cpp 1.7.1 |
| `asan`, `tsan`, `coverage` | everything, under a sanitizer or measured by the tests | the same |
| `bench` | the core and the benchmarks, optimized | nothing |
| `msvc`, `msvc-asan` | the core, the ActressMAS transport and the REST adapter | Windows, Visual Studio 2022 |
| `ios`, `android` | the core and the ActressMAS transport, without tests | Xcode; the Android NDK (`ANDROID_NDK_HOME`) |

Without Zenoh, add `-DCAM_TRANSPORT_ZENOH=OFF` to the `debug` preset; without OpenSSL, `-DCAM_TRANSPORT_MQTT=OFF`.

The build downloads what an option needs: raylib for the windows, libmosquitto for MQTT, cpp-httplib for REST, mimalloc
for `CAM_MIMALLOC`. Each archive is pinned by its SHA-256. With these options off, it works offline once the submodules
are there. With them, unpack the archives yourself and name their folders, such as
`-DFETCHCONTENT_SOURCE_DIR_LIBMOSQUITTO=<folder>`.

## The options

| Option | Default | What it does |
|---|---|---|
| `BUILD_EXAMPLES` | OFF | the examples |
| `CAM_EXAMPLES_GUI` | ON | the examples with a window; under Linux, they need the development packages of X11 and OpenGL |
| `CAM_BUILD_TESTS` | ON at the top level | the tests |
| `BUILD_BENCH` | OFF | the benchmarks |
| `BUILD_SHARED_LIBS` | OFF | the core as a shared library |
| `CAM_TRANSPORT_MQTT` | OFF | the MQTT transport |
| `CAM_TRANSPORT_ZENOH` | OFF | the Zenoh transport |
| `CAM_TRANSPORT_ACTRESSMAS` | OFF | the transport of the ActressMAS server |
| `CAM_ADAPTER_REST` | OFF | the REST adapter |
| `CAM_ADAPTER_REST_TLS` | ON, OFF under Windows | its HTTPS, when OpenSSL is found |
| `CAM_ADAPTER_MQTT` | ON with the MQTT transport | the MQTT adapter |
| `CAM_MIMALLOC` | OFF | [mimalloc](../allocator/README.md) for the programs that link it (macOS and Linux) |
| `CAM_NATIVE_ARCH` | OFF | a Release for the building machine only (GCC and Clang) |
| `CAM_INSTALL` | ON at the top level | the installation of the core |

The presets change some of these defaults: [`CMakePresets.json`](../CMakePresets.json).

A Release uses link-time optimization where the toolchain supports it, and runs on any machine of its architecture.

## From your own project

Take the sources, with `add_subdirectory` or `FetchContent`, or install the core:

``` bash
cmake --install build/release --prefix <folder>
```

``` cmake
find_package(CPPActressMAS CONFIG REQUIRED)   # CMAKE_PREFIX_PATH=<folder>
target_link_libraries(my_program PRIVATE CPPActressMAS::CPPActressMAS)
```

The targets have the same names both ways. The installed package holds the core alone, with the two libraries its
headers include (nlohmann/json and ordered-map); if your project already has their targets, it keeps them.

**The transports, the adapters and the allocator are not installed yet**: to use them, take the sources, turn their
option on, and link their library.

| Library | What it brings |
|---|---|
| `CPPActressMAS_transports` | every transport of the build, by `cam::transports::enable_all()` |
| `CPPActressMAS_mqtt`, `CPPActressMAS_zenoh`, `CPPActressMAS_actressmas` | one transport |
| `CPPActressMAS_rest_adapter`, `CPPActressMAS_mqtt_adapter` | one adapter |
| `CPPActressMAS_mimalloc` | [another allocator](../allocator/README.md) for your program, with `CAM_MIMALLOC` |

`cam_transport` is the former name of the core, kept as an alias. Under MSVC, the shared library exports all its
functions.

## The platforms

| Platform | What is tested at every change |
|---|---|
| macOS, Apple Silicon | the core, its examples, the Rust tools |
| Linux, x86-64 | gcc and clang, Debug and Release, address and thread sanitizers, MQTT with a broker, Zenoh, the Rust tools |
| Linux, arm64 | the core and its examples, with gcc and clang, Debug and Release |
| Windows, MSVC | the core, the ActressMAS transport, the REST adapter, the Rust tools; not MQTT nor Zenoh |
| iOS 16.3, Android API 24 | they compile; nothing runs |

What each job runs: [`tests/README.md`](../tests/README.md#what-the-ci-runs).

## Under Windows

With Visual Studio 2022 and CMake 3.25:

``` powershell
git submodule update --init --depth 1
tests\run.ps1                                       # builds and tests, Debug
tests\run.ps1 -Preset msvc-asan unit integration    # under AddressSanitizer
```

- **Long paths.** If a clone fails, run `git config --global core.longpaths true` first.
- **Two programs meet** through local sockets, from Windows 10 version 1803 on.
- **CMake by hand**: the Visual Studio generator needs `--config Debug` to build, and `-C Debug` for CTest.
- **MQTT and Zenoh are not built there by the CI.** These commands have never been tried:

``` powershell
# MQTT: libmosquitto needs OpenSSL and pthreads, from vcpkg
vcpkg install openssl pthreads --triplet x64-windows
cmake --preset msvc -DCAM_TRANSPORT_MQTT=ON -DVCPKG_TARGET_TRIPLET=x64-windows `
  -DCMAKE_TOOLCHAIN_FILE="$env:VCPKG_ROOT\scripts\buildsystems\vcpkg.cmake"

# Zenoh: the 1.7.1 archives of zenoh-c and zenoh-cpp for x86_64-pc-windows-msvc, unpacked into one folder
cmake --preset msvc -DCAM_TRANSPORT_ZENOH=ON -DCMAKE_PREFIX_PATH=<folder>
```

`zenohc.dll` must be beside the program or in the `PATH`. The firewall may ask for permission at the first run.

# REST adapter of CPPActressMAS, behind CAM_ADAPTER_REST: a library of its own over the core,
# CPPActressMAS_rest_adapter (docs/ADAPTERS.md).
#
# cpp-httplib is fetched by the project from a pinned archive: 0.69.0, MIT, one header (httplib.h). Its own CMake is not
# used (it would look for OpenSSL, zlib, Brotli and zstd by itself): HTTP only, no compression. The project publishes no
# checksum: the SHA-256 below was computed on the GitHub tag archive the day it was pinned (2026-12-02).

include(FetchContent)

if (POLICY CMP0135)
	cmake_policy(SET CMP0135 NEW)  # timestamps of the extracted archive: time of extraction
endif()

FetchContent_Declare(cpp_httplib
	URL https://github.com/yhirose/cpp-httplib/archive/refs/tags/v0.69.0.tar.gz
	URL_HASH SHA256=b3c60c5bc4c86dfa5b84281229d31c5ac975bc1b99707104fa912f9982e342f1
	SOURCE_SUBDIR not-added-here)
FetchContent_MakeAvailable(cpp_httplib)

add_library(CPPActressMAS_rest_adapter STATIC ${CMAKE_CURRENT_LIST_DIR}/RestAdapter.cpp ${CMAKE_CURRENT_LIST_DIR}/RestAdapter.h)
target_link_libraries(CPPActressMAS_rest_adapter PUBLIC CPPActressMAS::CPPActressMAS)
target_include_directories(CPPActressMAS_rest_adapter PUBLIC ${CAM_TRANSPORTS_INCLUDE_DIR})
# Public: the programs that play its clients (the example, the tests) use cpp-httplib too
target_include_directories(CPPActressMAS_rest_adapter SYSTEM PUBLIC ${cpp_httplib_SOURCE_DIR})
target_compile_options(CPPActressMAS_rest_adapter PRIVATE ${CAM_WARNING_OPTIONS})
target_compile_definitions(CPPActressMAS_rest_adapter PUBLIC CAM_ADAPTER_REST=1)

# mimalloc for the programs that ask for it, behind CAM_MIMALLOC: CPPActressMAS_mimalloc. A program linked to it takes
# all its memory from mimalloc, its other libraries included; nothing else in the project links it, so the option alone
# changes no program. Not part of the installed package.
#
# mimalloc 3.7.2 (MIT), built by the project from a pinned archive. The project publishes no checksum: the SHA-256 below
# was computed on the GitHub tag archive the day it was pinned (2026-12-26).

# Refused before anything is downloaded
if (NOT CMAKE_SYSTEM_NAME MATCHES "^(Darwin|Linux)$")
	message(FATAL_ERROR "CAM_MIMALLOC works under macOS and Linux only, not under ${CMAKE_SYSTEM_NAME}")
endif()
if (CAM_SANITIZER OR "${CMAKE_C_FLAGS} ${CMAKE_CXX_FLAGS}" MATCHES "-fsanitize")
	message(FATAL_ERROR "CAM_MIMALLOC does not go with a sanitizer: both replace the memory of the program")
endif()

include(FetchContent)

if (POLICY CMP0135)
	cmake_policy(SET CMP0135 NEW)  # timestamps of the extracted archive: time of extraction
endif()

FetchContent_Declare(mimalloc
	URL https://github.com/microsoft/mimalloc/archive/refs/tags/v3.7.2.tar.gz
	URL_HASH SHA256=17dc88504eeb6afd06608fb3ee9ded73e1b482a8a606fbccf195a0fd3200b7eb
	SOURCE_SUBDIR not-added-here)
FetchContent_MakeAvailable(mimalloc)

# Its object file alone, which its documentation advises to replace malloc
set(MI_BUILD_SHARED OFF CACHE BOOL "mimalloc as a shared library" FORCE)
set(MI_BUILD_TESTS OFF CACHE BOOL "Tests of mimalloc" FORCE)
set(MI_BUILD_OBJECT ON CACHE BOOL "mimalloc as an object file" FORCE)
# Huge pages of Linux, on by default in mimalloc 3: with them a program that sends many messages takes up to 1.7 times
# as long (docs/PERFORMANCE.md)
set(MI_ALLOW_THP OFF CACHE STRING "Huge pages of Linux in mimalloc")
# Without its installation rules
add_subdirectory(${mimalloc_SOURCE_DIR} ${mimalloc_BINARY_DIR} EXCLUDE_FROM_ALL)
# The warnings of a dependency are its own, never errors. Optimized unless the build is a Debug: the options given to
# the C++ alone (preset bench) do not reach its C.
set_target_properties(mimalloc-obj PROPERTIES COMPILE_WARNING_AS_ERROR OFF)
target_compile_options(mimalloc-obj PRIVATE $<$<NOT:$<CONFIG:Debug>>:-O3>)

# In an executable only: a library linked to it passes it on to its programs and holds none, for two copies of mimalloc
# in one program would each refuse the memory of the other
add_library(CPPActressMAS_mimalloc INTERFACE)
target_sources(CPPActressMAS_mimalloc INTERFACE
	$<$<STREQUAL:$<TARGET_PROPERTY:TYPE>,EXECUTABLE>:$<TARGET_OBJECTS:mimalloc-obj>>)
target_include_directories(CPPActressMAS_mimalloc SYSTEM INTERFACE ${mimalloc_SOURCE_DIR}/include)

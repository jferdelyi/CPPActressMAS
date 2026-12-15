cmake_minimum_required(VERSION 3.22)
# A static core reached through a transport library and directly: one copy on the link line where the linker allows
# it (CMake 3.29 and later; the Apple linker warns about the duplicate otherwise)
if (POLICY CMP0156)
	cmake_policy(SET CMP0156 NEW)
endif()
project(CPPActressMAS)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Third-party libraries are git submodules (ThirdParty/README.md): stop with a clear message when they are not checked out
foreach (l_header json/single_include/nlohmann/json.hpp ordered-map/include/tsl/ordered_map.h)
	if (NOT EXISTS ${CMAKE_CURRENT_LIST_DIR}/ThirdParty/${l_header})
		message(FATAL_ERROR "ThirdParty/${l_header} is missing: run git submodule update --init --depth 1")
	endif()
endforeach()
# The headers of the core and of the libraries its headers include: requirements of the core targets, so that whatever
# links the core (the transports, the examples, the tests) sees them, and nothing else does
set(CAM_CORE_INCLUDE_DIRS ${CMAKE_CURRENT_LIST_DIR}/CPPActressMAS
	${CMAKE_CURRENT_LIST_DIR}/ThirdParty/json/single_include ${CMAKE_CURRENT_LIST_DIR}/ThirdParty/ordered-map/include)

# The core has no network dependency: each network transport and each adapter is a library of its own over the core,
# behind its option, with its own dependencies (transports/), and Environment::connect(url) selects among the schemes
# registered (transport/Facade.h, register_scheme; transport/all/Transports.h registers those of this build in one
# call).
# A source file added later joins the next build without a new configuration (CONFIGURE_DEPENDS). The codec of the
# ActressMAS frames is in the core, its transport behind its option.
file(GLOB SOURCES CONFIGURE_DEPENDS
		${CMAKE_CURRENT_LIST_DIR}/CPPActressMAS/*.h**
		${CMAKE_CURRENT_LIST_DIR}/CPPActressMAS/*.hpp
		${CMAKE_CURRENT_LIST_DIR}/CPPActressMAS/*.cpp
		${CMAKE_CURRENT_LIST_DIR}/CPPActressMAS/transport/*.h
		${CMAKE_CURRENT_LIST_DIR}/CPPActressMAS/transport/*.cpp
		${CMAKE_CURRENT_LIST_DIR}/CPPActressMAS/transport/actressmas/ActressMasCodec.h
		${CMAKE_CURRENT_LIST_DIR}/CPPActressMAS/transport/actressmas/ActressMasCodec.cpp
		${CMAKE_CURRENT_LIST_DIR}/CPPActressMAS/transport/codec/*.h
		${CMAKE_CURRENT_LIST_DIR}/CPPActressMAS/transport/codec/*.cpp
		${CMAKE_CURRENT_LIST_DIR}/CPPActressMAS/transport/loopback/*.h
		${CMAKE_CURRENT_LIST_DIR}/CPPActressMAS/transport/loopback/*.cpp
		${CMAKE_CURRENT_LIST_DIR}/CPPActressMAS/transport/network/*.h
		${CMAKE_CURRENT_LIST_DIR}/CPPActressMAS/transport/network/*.cpp
		${CMAKE_CURRENT_LIST_DIR}/CPPActressMAS/detail/*.h
		${CMAKE_CURRENT_LIST_DIR}/CPPActressMAS/detail/*.hpp
		${CMAKE_CURRENT_LIST_DIR}/CPPActressMAS/detail/*.cpp
		${CMAKE_CURRENT_LIST_DIR}/CPPActressMAS/util/*.h
		${CMAKE_CURRENT_LIST_DIR}/CPPActressMAS/util/*.hpp
		${CMAKE_CURRENT_LIST_DIR}/CPPActressMAS/util/*.cpp
)

option(BUILD_STATIC "Enable building static library" ON)
option(BUILD_SHARED "Enable building shared library" ON)
option(BUILD_EXAMPLES "Enable building examples" OFF)
option(BUILD_BENCH "Enable building benchmarks (tests/bench/, performance protocol)" OFF)
option(CAM_BUILD_TESTS "Enable building tests (tests/, CTest)" ${PROJECT_IS_TOP_LEVEL})
option(CAM_TRANSPORT_MQTT "Build the MQTT transport (libmosquitto fetched and built by the project, needs OpenSSL)" OFF)
option(CAM_TRANSPORT_ZENOH "Build the Zenoh transport (zenoh-c and zenoh-cpp 1.7.1 from the system)" OFF)
option(CAM_TRANSPORT_ACTRESSMAS "Build the ActressMAS transport (a client of the ContainerServer of ActressMAS v3.1, C#; no dependency)" OFF)
# Adapters (docs/ADAPTERS.md): the MQTT one uses the libmosquitto of the MQTT transport, on with it, off without it
include(CMakeDependentOption)
cmake_dependent_option(CAM_ADAPTER_MQTT "Build the MQTT adapter (needs CAM_TRANSPORT_MQTT)" ON "CAM_TRANSPORT_MQTT" OFF)
# the REST one serves HTTP with cpp-httplib, fetched by the project
option(CAM_ADAPTER_REST "Build the REST adapter (cpp-httplib fetched by the project)" OFF)

# Warnings of the project, in every configuration, for the library, the tests, the benchmarks and the examples (GCC and
# Clang: -Wall -Wextra -Wpedantic; MSVC: /W4). Not for the dependencies built by the project.
set(CAM_WARNING_OPTIONS)
if (CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
	set(CAM_WARNING_OPTIONS -Wall -Wextra -Wpedantic)
elseif (MSVC)
	set(CAM_WARNING_OPTIONS /W4)
endif()

# Release of the project: CMake's own optimization flags (CMAKE_CXX_FLAGS_RELEASE), link-time optimization where the
# toolchain supports it, and code for the building machine only on request (the binaries of another machine may not run)
option(CAM_NATIVE_ARCH "Compile the Release for the building machine (-march=native, GCC and Clang)" OFF)
# Link-time optimization through CMake: /GL and /LTCG under MSVC, -flto=auto under GCC, -flto=thin under Clang, at
# compile and at link time. Checked only where a Release can be built.
set(l_ipo_supported NO)
get_property(l_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if (l_multi_config OR CMAKE_BUILD_TYPE STREQUAL "Release")
	include(CheckIPOSupported)
	check_ipo_supported(RESULT l_ipo_supported OUTPUT l_ipo_output LANGUAGES CXX)
	if (NOT l_ipo_supported)
		message(STATUS "Link-time optimization not supported by this toolchain, Release without it: ${l_ipo_output}")
	endif()
endif()
# In the cache, checked again at each configuration: what reads the configuration (the file API of CMake, the test
# structure.release_flags) knows whether the Release gets link-time optimization
set(CAM_IPO_SUPPORTED ${l_ipo_supported} CACHE INTERNAL "Link-time optimization supported by the toolchain")

# The Release options of a target of the project (the libraries, the examples). Generator expressions and the
# per-configuration property: the same in the multi-configuration generators (Visual Studio, Xcode, Ninja Multi-Config).
# No link-time optimization in a static library: its objects would be compiler bitcode, which a program linked without
# it cannot read (Clang and GNU ld); the program that links it optimizes at link time if it wants to.
function(cam_release_options p_target)
	get_target_property(l_type ${p_target} TYPE)
	if (CAM_IPO_SUPPORTED AND NOT l_type STREQUAL "STATIC_LIBRARY")
		set_property(TARGET ${p_target} PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
	endif()
	if (CAM_NATIVE_ARCH AND CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
		target_compile_options(${p_target} PRIVATE $<$<CONFIG:Release>:-march=native>)
	endif()
endfunction()

if (BUILD_STATIC)
	add_library(CPPActressMASStatic STATIC ${SOURCES})
	target_include_directories(CPPActressMASStatic PUBLIC ${CAM_CORE_INCLUDE_DIRS})
	target_compile_options(CPPActressMASStatic PRIVATE ${CAM_WARNING_OPTIONS})
	cam_release_options(CPPActressMASStatic)
	# Its file: under MSVC, apart from the import library of the shared one, a .lib file too
	if (MSVC)
		set_target_properties(CPPActressMASStatic PROPERTIES OUTPUT_NAME CPPActressMAS_static)
	else()
		set_target_properties(CPPActressMASStatic PROPERTIES OUTPUT_NAME CPPActressMAS)
	endif()
	if (WIN32)
		target_link_libraries(CPPActressMASStatic PUBLIC ws2_32)  # the machine scope of the loopback: local sockets
	endif()
endif()

if (BUILD_SHARED)
	add_library(CPPActressMAS SHARED ${SOURCES})
	target_include_directories(CPPActressMAS PUBLIC ${CAM_CORE_INCLUDE_DIRS})
	target_compile_options(CPPActressMAS PRIVATE ${CAM_WARNING_OPTIONS})
	cam_release_options(CPPActressMAS)
	# Under Windows, a DLL exports nothing unless told: all its functions, none of its data (the core has no exported
	# data: no static data member outside the inline ones)
	set_target_properties(CPPActressMAS PROPERTIES WINDOWS_EXPORT_ALL_SYMBOLS ON)
	if (WIN32)
		target_link_libraries(CPPActressMAS PUBLIC ws2_32)  # the machine scope of the loopback: local sockets
	endif()
endif()

# Core target the transports, the facade, the examples and the tests link to.
if (TARGET CPPActressMAS)
	set(CAM_CORE_TARGET CPPActressMAS)
else()
	set(CAM_CORE_TARGET CPPActressMASStatic)
endif()

# The helpers of the tests (tests/support/): their headers, for the tests of every folder, and for the examples that
# share the .NET helpers of the harness (DotNet.hpp) until they are rewritten without them; an interface builds nothing
add_library(cam_test_support INTERFACE)
add_library(CPPActressMAS::test_support ALIAS cam_test_support)
target_include_directories(cam_test_support INTERFACE ${CMAKE_CURRENT_LIST_DIR}/tests/support)
# doctest is a dependency: its warnings are not those of the project
target_include_directories(cam_test_support SYSTEM INTERFACE ${CMAKE_CURRENT_LIST_DIR}/ThirdParty/doctest)

# What the tests of every folder share (tests/support/CamTests.cmake), before any folder of tests
if (CAM_BUILD_TESTS)
	enable_testing()
	include(${CMAKE_CURRENT_LIST_DIR}/tests/support/CamTests.cmake)
endif()

# Network transports and adapters (transports/): each one a library of its own over the core (CAM_CORE_TARGET), which
# its user links and registers (transport/all/Transports.h: cam::transports::enable_all(), library
# CPPActressMAS_transports), and their tests
add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/transports)

# Compatibility name of the former facade library: the facade is part of the core now.
add_library(cam_transport INTERFACE)
target_link_libraries(cam_transport INTERFACE ${CAM_CORE_TARGET})

# The examples (BUILD_EXAMPLES), and their tests with the comparison with the C#, built with the tests
if (BUILD_EXAMPLES OR CAM_BUILD_TESTS)
	add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/Examples)
endif()

if (CAM_BUILD_TESTS)
	add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/tests)
endif()

if (BUILD_BENCH)
	add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/tests/bench)
endif()

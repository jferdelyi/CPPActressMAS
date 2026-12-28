cmake_minimum_required(VERSION 3.22)
# A static core reached through a transport library and directly: one copy on the link line where the linker allows
# it (CMake 3.29 and later; the Apple linker warns about the duplicate otherwise)
if (POLICY CMP0156)
	cmake_policy(SET CMP0156 NEW)
endif()
project(CPPActressMAS)
include(GNUInstallDirs)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Installation of the core and of its CMake package (cmake --install; find_package(CPPActressMAS)). Not when the core is
# part of another project, which installs what it wants.
option(CAM_INSTALL "Install the core and its CMake package" ${PROJECT_IS_TOP_LEVEL})

# Third-party libraries are git submodules (ThirdParty/README.md): stop with a clear message when they are not checked out
foreach (l_file json/CMakeLists.txt ordered-map/CMakeLists.txt)
	if (NOT EXISTS ${CMAKE_CURRENT_LIST_DIR}/ThirdParty/${l_file})
		message(FATAL_ERROR "ThirdParty/${l_file} is missing: run git submodule update --init --depth 1")
	endif()
endforeach()
# nlohmann/json and tsl/ordered-map, which the headers of the core include: their own targets and packages, from the
# submodules unless the project that includes the core has them already. Installed with the core, whose package finds
# them; when the core is not installed, their installation rules are left out too (EXCLUDE_FROM_ALL).
set(l_exclude)
if (NOT CAM_INSTALL)
	set(l_exclude EXCLUDE_FROM_ALL)
endif()
set(CAM_JSON_VERSION)
if (NOT TARGET nlohmann_json::nlohmann_json)
	set(JSON_Install ${CAM_INSTALL})
	set(JSON_MultipleHeaders OFF)  # the amalgamated header
	add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/ThirdParty/json ${CMAKE_CURRENT_BINARY_DIR}/ThirdParty/json ${l_exclude})
	get_directory_property(CAM_JSON_VERSION DIRECTORY ${CMAKE_CURRENT_LIST_DIR}/ThirdParty/json
		DEFINITION nlohmann_json_VERSION)
endif()
set(CAM_ORDERED_MAP_VERSION)
if (NOT TARGET tsl::ordered_map)
	add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/ThirdParty/ordered-map ${CMAKE_CURRENT_BINARY_DIR}/ThirdParty/ordered-map
		${l_exclude})
	get_directory_property(CAM_ORDERED_MAP_VERSION DIRECTORY ${CMAKE_CURRENT_LIST_DIR}/ThirdParty/ordered-map
		DEFINITION tsl-ordered-map_VERSION)
endif()

# The core has no network dependency: each network transport and each adapter is a library of its own over the core,
# behind its option, with its own dependencies (transports/), and Environment::connect(url) selects among the schemes
# registered (transport/Facade.h, register_scheme; transport/all/Transports.h registers those of this build in one
# call).
# The public headers are in include/CPPActressMAS (what a program or a transport includes, and the headers these
# include), the sources and the internal headers in src/CPPActressMAS, at the same relative paths. A source file added
# later joins the next build without a new configuration (CONFIGURE_DEPENDS). The codec of the ActressMAS frames is in
# the core, its transport behind its option.
file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS
		${CMAKE_CURRENT_LIST_DIR}/include/CPPActressMAS/*.h
		${CMAKE_CURRENT_LIST_DIR}/include/CPPActressMAS/*.hpp
		${CMAKE_CURRENT_LIST_DIR}/src/CPPActressMAS/*.h
		${CMAKE_CURRENT_LIST_DIR}/src/CPPActressMAS/*.hpp
		${CMAKE_CURRENT_LIST_DIR}/src/CPPActressMAS/*.cpp
)

option(BUILD_SHARED_LIBS "Build the core as a shared library (static otherwise)" OFF)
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
# HTTPS when OpenSSL 3 or 4 is found, HTTP only otherwise; not tried on Windows, so off there unless asked
if (WIN32)
	set(l_rest_tls OFF)
else()
	set(l_rest_tls ON)
endif()
cmake_dependent_option(CAM_ADAPTER_REST_TLS "Serve HTTPS with the REST adapter when OpenSSL is found" ${l_rest_tls}
	"CAM_ADAPTER_REST" OFF)
# Never linked to the core nor to an example: a program takes it by linking CPPActressMAS_mimalloc (allocator/)
option(CAM_MIMALLOC "Offer mimalloc to the programs that link CPPActressMAS_mimalloc (macOS, Linux)" OFF)

# Warnings of the project, in every configuration, for the library, the tests, the benchmarks and the examples (GCC and
# Clang: -Wall -Wextra -Wpedantic -Wshadow; MSVC: /W4). Not for the dependencies built by the project.
set(CAM_WARNING_OPTIONS)
if (CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
	# A variable that hides another one: gcc also counts the members with -Wshadow, clang and MSVC do not
	set(CAM_WARNING_OPTIONS -Wall -Wextra -Wpedantic $<IF:$<CXX_COMPILER_ID:GNU>,-Wshadow=local,-Wshadow>)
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

# The core, shared or static (BUILD_SHARED_LIBS). Its headers, in this tree as once installed:
# #include <CPPActressMAS/Environment.h> (include/ is the public include folder of the tree, src/ the one of the core
# alone, for its internal headers).
add_library(CPPActressMAS ${SOURCES})
add_library(CPPActressMAS::CPPActressMAS ALIAS CPPActressMAS)
target_include_directories(CPPActressMAS PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_LIST_DIR}/include>
	$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}> PRIVATE ${CMAKE_CURRENT_LIST_DIR}/src)
target_link_libraries(CPPActressMAS PUBLIC nlohmann_json::nlohmann_json tsl::ordered_map)
target_compile_features(CPPActressMAS PUBLIC cxx_std_20)  # its headers need it: whoever links the core compiles in C++20
target_compile_options(CPPActressMAS PRIVATE ${CAM_WARNING_OPTIONS})
cam_release_options(CPPActressMAS)
# Under Windows, a DLL exports nothing unless told: all its functions, none of its data (the core has no exported data:
# no static data member outside the inline ones)
set_target_properties(CPPActressMAS PROPERTIES WINDOWS_EXPORT_ALL_SYMBOLS ON)
if (WIN32)
	target_link_libraries(CPPActressMAS PUBLIC ws2_32)  # the machine scope of the loopback: local sockets
endif()

# Installation (CAM_INSTALL): the library, its headers, its package and the licences; nlohmann/json and tsl/ordered-map
# install their own headers and packages
if (CAM_INSTALL)
	include(CMakePackageConfigHelpers)
	set(l_package_dir ${CMAKE_INSTALL_LIBDIR}/cmake/CPPActressMAS)
	install(TARGETS CPPActressMAS EXPORT CPPActressMASTargets
		ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
		LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
		RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
	install(DIRECTORY ${CMAKE_CURRENT_LIST_DIR}/include/CPPActressMAS/
		DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/CPPActressMAS
		FILES_MATCHING PATTERN "*.h" PATTERN "*.hpp" PATTERN "*.proto" REGEX "/\\.[^/]*$" EXCLUDE)
	install(FILES ${CMAKE_CURRENT_LIST_DIR}/LICENSE ${CMAKE_CURRENT_LIST_DIR}/LICENSE-ActressMAS
		DESTINATION ${CMAKE_INSTALL_DOCDIR})
	install(FILES ${CMAKE_CURRENT_LIST_DIR}/ThirdParty/json/LICENSE.MIT DESTINATION ${CMAKE_INSTALL_DOCDIR}
		RENAME LICENSE-nlohmann-json)
	install(FILES ${CMAKE_CURRENT_LIST_DIR}/ThirdParty/ordered-map/LICENSE DESTINATION ${CMAKE_INSTALL_DOCDIR}
		RENAME LICENSE-tsl-ordered-map)
	install(EXPORT CPPActressMASTargets NAMESPACE CPPActressMAS:: DESTINATION ${l_package_dir})
	configure_package_config_file(${CMAKE_CURRENT_LIST_DIR}/packaging/CPPActressMASConfig.cmake.in
		${CMAKE_CURRENT_BINARY_DIR}/CPPActressMASConfig.cmake INSTALL_DESTINATION ${l_package_dir})
	install(FILES ${CMAKE_CURRENT_BINARY_DIR}/CPPActressMASConfig.cmake DESTINATION ${l_package_dir})
endif()

# The internal headers of the core (src/CPPActressMAS: the loopback transport, the compact and json codecs, the answers
# of the administration channel), for the tests that reach them; neither transports/ nor Examples/ link it
# (support/check_boundaries.cmake). An interface builds nothing.
add_library(cam_core_internal INTERFACE)
target_include_directories(cam_core_internal INTERFACE ${CMAKE_CURRENT_LIST_DIR}/src)
target_link_libraries(cam_core_internal INTERFACE CPPActressMAS::CPPActressMAS)

# The helpers of the tests (tests/support/): their headers, for the tests of every folder; an interface builds nothing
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

# Network transports and adapters (transports/): each one a library of its own over the core, which
# its user links and registers (transport/all/Transports.h: cam::transports::enable_all(), library
# CPPActressMAS_transports), and their tests
add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/transports)

# Another allocator, for the programs that link it
if (CAM_MIMALLOC)
	add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/allocator)
endif()

# Compatibility name of the former facade library: the facade is part of the core now.
add_library(cam_transport INTERFACE)
target_link_libraries(cam_transport INTERFACE CPPActressMAS::CPPActressMAS)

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

# Zenoh transport of CPPActressMAS, behind CAM_TRANSPORT_ZENOH: a library of its own over the core, CPPActressMAS_zenoh,
# which registers the scheme zenoh:// when its user calls cam::transport::zenoh::enable().
#
# zenoh-c and zenoh-cpp come from the system at one exact pinned version. On macOS the static zenoh-c
# library is linked: the shared one installed here has a broken install name (ENV.md), and a static link keeps
# the executables self-contained. Elsewhere the shared library is preferred when the package provides it:
# ThreadSanitizer then sees the Rust runtime as a module of its own and ignores the synchronisation it cannot
# instrument (tests/support/tsan_suppressions.txt of the core). Their include directories are imported ones, treated as
# system headers.

find_package(zenohc 1.7.1 EXACT QUIET)
find_package(zenohcxx 1.7.1 EXACT QUIET)
if (NOT zenohc_FOUND OR NOT zenohcxx_FOUND)
	message(FATAL_ERROR "CAM_TRANSPORT_ZENOH needs zenoh-c and zenoh-cpp 1.7.1 (find_package zenohc, zenohcxx): "
		"install them, point zenohc_DIR and zenohcxx_DIR at them, or configure with -DCAM_TRANSPORT_ZENOH=OFF")
endif()

if (APPLE OR NOT TARGET zenohc::shared)
	set(CAM_ZENOHC_TARGET zenohc::static)
else()
	set(CAM_ZENOHC_TARGET zenohc::shared)
endif()

# The imported targets of the packages are local to this directory: the programs that drive Zenoh themselves (the
# benchmarks) are defined in other ones.
set_target_properties(zenohcxx PROPERTIES IMPORTED_GLOBAL TRUE)

add_library(CPPActressMAS_zenoh STATIC ${CMAKE_CURRENT_LIST_DIR}/ZenohTransport.cpp ${CMAKE_CURRENT_LIST_DIR}/ZenohTransport.h
	${CMAKE_CURRENT_LIST_DIR}/../ThreadSanitizer.h)
# Over the core: one registry of the schemes for the program, its transports and its tests. The zenoh-cpp headers
# need ZENOHCXX_ZENOHC; only the transport source includes them.
target_link_libraries(CPPActressMAS_zenoh PUBLIC CPPActressMAS::CPPActressMAS PRIVATE zenohcxx ${CAM_ZENOHC_TARGET})
target_include_directories(CPPActressMAS_zenoh PUBLIC ${CAM_TRANSPORTS_INCLUDE_DIR})
target_compile_options(CPPActressMAS_zenoh PRIVATE ${CAM_WARNING_OPTIONS})
target_compile_definitions(CPPActressMAS_zenoh PRIVATE ZENOHCXX_ZENOHC PUBLIC CAM_TRANSPORT_ZENOH=1)

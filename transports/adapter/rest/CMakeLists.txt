# REST adapter of CPPActressMAS, behind CAM_ADAPTER_REST: a library of its own over the core,
# CPPActressMAS_rest_adapter (docs/ADAPTERS.md).
#
# cpp-httplib is fetched by the project from a pinned archive: 0.71.0, MIT, one header (httplib.h). Its own CMake is not
# used (it would look for OpenSSL, zlib, Brotli and zstd by itself): no compression, and HTTPS with the OpenSSL found here
# (CAM_ADAPTER_REST_TLS). The project publishes no checksum: the SHA-256 below was computed on the GitHub tag archive the
# day it was pinned (2026-12-16).

include(FetchContent)

if (POLICY CMP0135)
	cmake_policy(SET CMP0135 NEW)  # timestamps of the extracted archive: time of extraction
endif()

FetchContent_Declare(cpp_httplib
	URL https://github.com/yhirose/cpp-httplib/archive/refs/tags/v0.71.0.tar.gz
	URL_HASH SHA256=b66e15b68cd154e44192fcf76299d5b13c88a820361b14b48da75702f43a6bd0
	SOURCE_SUBDIR not-added-here)
FetchContent_MakeAvailable(cpp_httplib)

add_library(CPPActressMAS_rest_adapter STATIC ${CMAKE_CURRENT_LIST_DIR}/RestAdapter.cpp ${CMAKE_CURRENT_LIST_DIR}/RestAdapter.h)
target_link_libraries(CPPActressMAS_rest_adapter PUBLIC CPPActressMAS::CPPActressMAS)
target_include_directories(CPPActressMAS_rest_adapter PUBLIC ${CAM_TRANSPORTS_INCLUDE_DIR})
# Public: the programs that play its clients (the example, the tests) use cpp-httplib too
target_include_directories(CPPActressMAS_rest_adapter SYSTEM PUBLIC ${cpp_httplib_SOURCE_DIR})
target_compile_options(CPPActressMAS_rest_adapter PRIVATE ${CAM_WARNING_OPTIONS})
target_compile_definitions(CPPActressMAS_rest_adapter PUBLIC CAM_ADAPTER_REST=1)

if (CAM_ADAPTER_REST_TLS)
	find_package(OpenSSL 3.0)
	if (OpenSSL_FOUND)
		# Public: the classes of httplib.h change with it, and must be the same in every file of a program
		target_compile_definitions(CPPActressMAS_rest_adapter PUBLIC CPPHTTPLIB_OPENSSL_SUPPORT=1)
		target_link_libraries(CPPActressMAS_rest_adapter PUBLIC OpenSSL::SSL OpenSSL::Crypto)
		if (APPLE)
			# The authorities of the system, which its clients read
			target_link_libraries(CPPActressMAS_rest_adapter PUBLIC "-framework CoreFoundation" "-framework Security"
				"-framework CFNetwork")
		endif()
	else()
		message(STATUS "REST adapter: OpenSSL 3 or later not found, HTTP only")
	endif()
endif()

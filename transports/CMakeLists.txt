# The optional modules of CPPActressMAS: the network transports and the adapters, each one a library of its own over
# the core, behind its option (root CMakeLists.txt), and their tests. Meant to become a repository of its own, it sees
# the core only through its targets (CPPActressMAS::CPPActressMAS, CPPActressMAS::test_support) and the helpers of the tests
# (CamTests.cmake). Its headers are included as <transport/...> and <adapter/...>, as when they were in the core.

# The include root of these headers, public on each library
set(CAM_TRANSPORTS_INCLUDE_DIR ${CMAKE_CURRENT_LIST_DIR})

# OpenSSL, for the MQTT transport and the HTTPS of the REST adapter: on macOS, the openssl formula of Homebrew when
# nothing else is given
if (APPLE AND NOT OPENSSL_ROOT_DIR AND NOT DEFINED ENV{OPENSSL_ROOT_DIR} AND IS_DIRECTORY /opt/homebrew/opt/openssl)
	set(OPENSSL_ROOT_DIR /opt/homebrew/opt/openssl)
endif()

if (CAM_TRANSPORT_MQTT)
	add_subdirectory(transport/mqtt)
endif()
if (CAM_TRANSPORT_ZENOH)
	add_subdirectory(transport/zenoh)
endif()
if (CAM_TRANSPORT_ACTRESSMAS)
	add_subdirectory(transport/actressmas)
endif()
# The network transports of this build in one library, always built (cam::transports::enable_all())
add_subdirectory(transport/all)
if (CAM_ADAPTER_MQTT)
	add_subdirectory(adapter/mqtt)
endif()
if (CAM_ADAPTER_REST)
	add_subdirectory(adapter/rest)
endif()

if (CAM_BUILD_TESTS)
	add_subdirectory(tests)
endif()

# MQTT transport of CPPActressMAS, behind CAM_TRANSPORT_MQTT: a library of its own over the core, CPPActressMAS_mqtt,
# which registers the schemes mqtt:// and mqtts:// when its user calls cam::transport::mqtt::enable().
#
# libmosquitto is built by the project from a pinned archive: Eclipse Mosquitto 2.1.4, client library only (no broker,
# no clients, no apps, no plugins, no C++ wrapper, no websockets), static, threaded (the simulation thread publishes
# while the loop thread reads), with TLS (OpenSSL 3 or 4 of the system). Its common code needs cJSON, built by the
# project as well from a pinned archive (cJSON 1.7.19). Neither project publishes a checksum: each SHA-256 below was
# computed on the GitHub tag archive the day it was pinned (2026-12-16).

# libmosquitto 2.1 needs CMake 3.24, the MQTT transport too (FetchContent answers its find_package of cJSON)
if (CMAKE_VERSION VERSION_LESS 3.24)
	message(FATAL_ERROR "CAM_TRANSPORT_MQTT needs CMake 3.24 or later (libmosquitto 2.1), found ${CMAKE_VERSION}")
endif()

include(FetchContent)

if (POLICY CMP0135)
	cmake_policy(SET CMP0135 NEW)  # timestamps of the extracted archive: time of extraction
endif()

# cJSON: its own CMake is not used, the project builds cJSON.c as one static library, named cjson as libmosquitto links
# it, whatever BUILD_SHARED_LIBS says. The find_package(cJSON) of libmosquitto finds this one, never another on the
# system.
FetchContent_Declare(cJSON
	URL https://github.com/DaveGamble/cJSON/archive/refs/tags/v1.7.19.tar.gz
	URL_HASH SHA256=7fa616e3046edfa7a28a32d5f9eacfd23f92900fe1f8ccd988c1662f30454562
	SOURCE_SUBDIR not-added-here
	OVERRIDE_FIND_PACKAGE)
FetchContent_MakeAvailable(cJSON)
# libmosquitto includes it as <cjson/cJSON.h>
set(CJSON_INCLUDE_DIRS ${CMAKE_CURRENT_BINARY_DIR}/cjson-include)
configure_file(${cjson_SOURCE_DIR}/cJSON.h ${CJSON_INCLUDE_DIRS}/cjson/cJSON.h COPYONLY)
add_library(cjson STATIC ${cjson_SOURCE_DIR}/cJSON.c)
target_include_directories(cjson SYSTEM PUBLIC ${CJSON_INCLUDE_DIRS})
set_target_properties(cjson PROPERTIES POSITION_INDEPENDENT_CODE ON)
# A static library under Windows: neither dllexport nor dllimport
target_compile_definitions(cjson PUBLIC $<$<BOOL:${WIN32}>:CJSON_HIDE_SYMBOLS>)

FetchContent_Declare(libmosquitto
	URL https://github.com/eclipse-mosquitto/mosquitto/archive/refs/tags/v2.1.4.tar.gz
	URL_HASH SHA256=11de1aac1a700a85031e744ad6a93661835d8e716bc21d1e40c94eb507b670ef
	SOURCE_SUBDIR not-added-here)
FetchContent_MakeAvailable(libmosquitto)

set(WITH_BROKER OFF CACHE BOOL "Mosquitto broker" FORCE)
set(WITH_CLIENTS OFF CACHE BOOL "Mosquitto command line clients" FORCE)
set(WITH_APPS OFF CACHE BOOL "Mosquitto apps" FORCE)
set(WITH_PLUGINS OFF CACHE BOOL "Mosquitto plugins" FORCE)
set(WITH_DOCS OFF CACHE BOOL "Mosquitto documentation" FORCE)
set(WITH_TESTS OFF CACHE BOOL "Mosquitto tests" FORCE)
set(WITH_LIB_CPP OFF CACHE BOOL "Mosquitto C++ wrapper" FORCE)
set(WITH_CTRL_SHELL OFF CACHE BOOL "Shell of mosquitto_ctrl" FORCE)
set(WITH_STATIC_LIBRARIES ON CACHE BOOL "libmosquitto static" FORCE)
set(WITH_SHARED_LIBCOMMON OFF CACHE BOOL "Common code of Mosquitto in libmosquitto, not a library of its own" FORCE)
set(WITH_PIC ON CACHE BOOL "libmosquitto static with PIC" FORCE)
set(WITH_THREADING ON CACHE BOOL "libmosquitto locks (publish from another thread)" FORCE)
set(WITH_TLS ON CACHE BOOL "libmosquitto TLS" FORCE)
# Link-time optimization is the choice of the program, not of a dependency (structure.release_flags)
set(WITH_LTO OFF CACHE BOOL "" FORCE)
# Allocation counters of the broker: plain globals, which the threads of a client would race on
set(INC_MEMTRACK OFF CACHE BOOL "" FORCE)
set(WITH_WEBSOCKETS OFF CACHE BOOL "" FORCE)
set(WITH_TLS_PSK OFF CACHE BOOL "" FORCE)
set(WITH_SRV OFF CACHE BOOL "" FORCE)
set(WITH_SOCKS OFF CACHE BOOL "" FORCE)
set(WITH_UNIX_SOCKETS OFF CACHE BOOL "" FORCE)
set(WITH_DLT OFF CACHE BOOL "" FORCE)
# libmosquitto 2.1 builds against OpenSSL 3 or 4, not older. On macOS, the openssl formula of Homebrew when nothing
# else is given.
if (APPLE AND NOT OPENSSL_ROOT_DIR AND NOT DEFINED ENV{OPENSSL_ROOT_DIR} AND IS_DIRECTORY /opt/homebrew/opt/openssl)
	set(OPENSSL_ROOT_DIR /opt/homebrew/opt/openssl)
endif()
find_package(OpenSSL 3.0 REQUIRED)
add_subdirectory(${libmosquitto_SOURCE_DIR} ${libmosquitto_BINARY_DIR} EXCLUDE_FROM_ALL)
# The warnings of the dependencies are theirs: counted apart, never errors, even when CMAKE_COMPILE_WARNING_AS_ERROR
# (tests/run.sh, the CI) makes those of the project errors
set_target_properties(cjson libmosquitto_common libmosquitto_static PROPERTIES COMPILE_WARNING_AS_ERROR OFF)

add_library(CPPActressMAS_mqtt STATIC ${CMAKE_CURRENT_LIST_DIR}/MqttTransport.cpp ${CMAKE_CURRENT_LIST_DIR}/MqttTransport.h
	${CMAKE_CURRENT_LIST_DIR}/../ThreadSanitizer.h ${CMAKE_CURRENT_LIST_DIR}/MosquittoLibrary.h ${CMAKE_CURRENT_LIST_DIR}/MosquittoLoop.cpp ${CMAKE_CURRENT_LIST_DIR}/MosquittoLoop.h
	${CMAKE_CURRENT_LIST_DIR}/MosquittoTls.cpp ${CMAKE_CURRENT_LIST_DIR}/MosquittoTls.h)
# Over the core: one registry of the schemes for the program, its transports and its tests
target_link_libraries(CPPActressMAS_mqtt PUBLIC CPPActressMAS::CPPActressMAS PRIVATE libmosquitto_static cjson)
target_include_directories(CPPActressMAS_mqtt PUBLIC ${CAM_TRANSPORTS_INCLUDE_DIR})
target_compile_options(CPPActressMAS_mqtt PRIVATE ${CAM_WARNING_OPTIONS})
# libmosquitto headers are a dependency: system headers, their warnings are not the project's; they include the header
# of cJSON, which the cjson target gives. The MQTT adapter gives them to the programs that drive a broker themselves.
target_include_directories(CPPActressMAS_mqtt SYSTEM PRIVATE ${libmosquitto_SOURCE_DIR}/include)
# Its users know it is there
target_compile_definitions(CPPActressMAS_mqtt PUBLIC CAM_TRANSPORT_MQTT=1)

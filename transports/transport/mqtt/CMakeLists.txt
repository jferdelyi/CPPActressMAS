# MQTT transport of CPPActressMAS, behind CAM_TRANSPORT_MQTT: a library of its own over the core, CPPActressMAS_mqtt,
# which registers the schemes mqtt:// and mqtts:// when its user calls cam::transport::mqtt::enable().
#
# libmosquitto is built by the project from a pinned archive: Eclipse Mosquitto 2.0.22, client library
# only (no broker, no clients, no cJSON, no C++ wrapper), static, threaded (the simulation thread publishes
# while the loop thread reads), with TLS (OpenSSL of the system). The project publishes no checksum: the
# SHA-256 below was computed on the GitHub tag archive the day it was pinned (2026-10-04).

include(FetchContent)

if (POLICY CMP0135)
	cmake_policy(SET CMP0135 NEW)  # timestamps of the extracted archive: time of extraction
endif()

FetchContent_Declare(libmosquitto
	URL https://github.com/eclipse-mosquitto/mosquitto/archive/refs/tags/v2.0.22.tar.gz
	URL_HASH SHA256=a2850bd168cd9f1baa954c30994167f9f8c54ee4966ef34738620a48f63657d5
	SOURCE_SUBDIR not-added-here)
FetchContent_MakeAvailable(libmosquitto)

set(WITH_BROKER OFF CACHE BOOL "Mosquitto broker" FORCE)
set(WITH_CLIENTS OFF CACHE BOOL "Mosquitto command line clients" FORCE)
set(WITH_APPS OFF CACHE BOOL "Mosquitto apps" FORCE)
set(WITH_PLUGINS OFF CACHE BOOL "Mosquitto plugins" FORCE)
set(WITH_CJSON OFF CACHE BOOL "Mosquitto cJSON support" FORCE)
set(DOCUMENTATION OFF CACHE BOOL "Mosquitto documentation" FORCE)
set(WITH_LIB_CPP OFF CACHE BOOL "Mosquitto C++ wrapper" FORCE)
set(WITH_STATIC_LIBRARIES ON CACHE BOOL "libmosquitto static" FORCE)
set(WITH_PIC ON CACHE BOOL "libmosquitto static with PIC" FORCE)
set(WITH_THREADING ON CACHE BOOL "libmosquitto locks (publish from another thread)" FORCE)
set(WITH_TLS ON CACHE BOOL "libmosquitto TLS" FORCE)
set(WITH_TLS_PSK OFF CACHE BOOL "" FORCE)
set(WITH_SRV OFF CACHE BOOL "" FORCE)
set(WITH_SOCKS OFF CACHE BOOL "" FORCE)
set(WITH_UNIX_SOCKETS OFF CACHE BOOL "" FORCE)
set(WITH_DLT OFF CACHE BOOL "" FORCE)
# libmosquitto 2.0.22 does not build against OpenSSL 4 (tls_mosq.c), the openssl formula of Homebrew since
# 2026-11: on macOS, OpenSSL 3 of Homebrew when nothing else is given.
if (APPLE AND NOT OPENSSL_ROOT_DIR AND NOT DEFINED ENV{OPENSSL_ROOT_DIR} AND IS_DIRECTORY /opt/homebrew/opt/openssl@3)
	set(OPENSSL_ROOT_DIR /opt/homebrew/opt/openssl@3)
endif()
add_subdirectory(${libmosquitto_SOURCE_DIR} ${libmosquitto_BINARY_DIR} EXCLUDE_FROM_ALL)

add_library(CPPActressMAS_mqtt STATIC ${CMAKE_CURRENT_LIST_DIR}/MqttTransport.cpp ${CMAKE_CURRENT_LIST_DIR}/MqttTransport.h
	${CMAKE_CURRENT_LIST_DIR}/MosquittoLibrary.h)
# Over the core: one registry of the schemes for the program, its transports and its tests
target_link_libraries(CPPActressMAS_mqtt PUBLIC CPPActressMAS::CPPActressMAS PRIVATE libmosquitto_static)
target_include_directories(CPPActressMAS_mqtt PUBLIC ${CAM_TRANSPORTS_INCLUDE_DIR})
target_compile_options(CPPActressMAS_mqtt PRIVATE ${CAM_WARNING_OPTIONS})
# libmosquitto headers are a dependency: system headers, their warnings are not the project's. The MQTT adapter gives
# them to the programs that drive a broker themselves.
target_include_directories(CPPActressMAS_mqtt SYSTEM PRIVATE ${libmosquitto_SOURCE_DIR}/include)
# Its users know it is there
target_compile_definitions(CPPActressMAS_mqtt PUBLIC CAM_TRANSPORT_MQTT=1)

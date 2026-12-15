# A project outside CPPActressMAS (support/check_install.cmake): it finds the installed core (find_package), or adds its
# sources as a subproject when CAM_CORE_SOURCE names them, and links CPPActressMAS::CPPActressMAS either way
cmake_minimum_required(VERSION 3.22)
project(CPPActressMASInstallConsumer CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if (CAM_CORE_SOURCE)
	add_subdirectory(${CAM_CORE_SOURCE} ${CMAKE_CURRENT_BINARY_DIR}/CPPActressMAS)
else()
	find_package(CPPActressMAS CONFIG REQUIRED)
endif()

add_executable(install_consumer ${CMAKE_CURRENT_LIST_DIR}/main.cpp)
target_link_libraries(install_consumer PRIVATE CPPActressMAS::CPPActressMAS)

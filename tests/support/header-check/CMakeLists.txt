# Compiles each header of the core alone (support/check_headers.cmake): one source file per header, which includes it
# as a project outside CPPActressMAS does (#include <CPPActressMAS/...>) and nothing else. Under libc++, the standard
# headers do not include each other (_LIBCPP_REMOVE_TRANSITIVE_INCLUDES): a header that uses a standard name without
# including its header fails. Nothing is linked.
cmake_minimum_required(VERSION 3.22)
project(CPPActressMASHeaderCheck CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if (NOT CAM_CORE_SOURCE)
	message(FATAL_ERROR "CAM_CORE_SOURCE: the source folder of CPPActressMAS")
endif()
add_subdirectory(${CAM_CORE_SOURCE} ${CMAKE_CURRENT_BINARY_DIR}/CPPActressMAS EXCLUDE_FROM_ALL)

file(GLOB_RECURSE l_headers RELATIVE ${CAM_CORE_SOURCE}/src ${CAM_CORE_SOURCE}/src/CPPActressMAS/*.h
	${CAM_CORE_SOURCE}/src/CPPActressMAS/*.hpp)
list(SORT l_headers)
set(l_sources)
foreach (l_header IN LISTS l_headers)
	string(MAKE_C_IDENTIFIER "${l_header}" l_name)
	set(l_source ${CMAKE_CURRENT_BINARY_DIR}/headers/${l_name}.cpp)
	file(CONFIGURE OUTPUT ${l_source} CONTENT "#include <${l_header}>\n")
	list(APPEND l_sources ${l_source})
endforeach()
list(LENGTH l_headers l_count)
if (l_count EQUAL 0)
	message(FATAL_ERROR "header check: no header under ${CAM_CORE_SOURCE}/src/CPPActressMAS")
endif()
message(STATUS "header check: ${l_count} headers")

add_library(header_check OBJECT ${l_sources})
target_link_libraries(header_check PRIVATE CPPActressMAS::CPPActressMAS)
target_compile_definitions(header_check PRIVATE _LIBCPP_REMOVE_TRANSITIVE_INCLUDES)

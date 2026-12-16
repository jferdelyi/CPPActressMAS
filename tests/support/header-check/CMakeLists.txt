# Compiles each header of the core alone (support/check_headers.cmake): one source file per header, which includes it
# as a project outside CPPActressMAS does (#include <CPPActressMAS/...>) and nothing else. A public header
# (include/CPPActressMAS) sees the public include folder only, as a program does: one that includes an internal header
# fails. An internal header (src/CPPActressMAS) sees both, as the core does. Under libc++, the standard headers do not
# include each other (_LIBCPP_REMOVE_TRANSITIVE_INCLUDES): a header that uses a standard name without including its
# header fails. Nothing is linked.
cmake_minimum_required(VERSION 3.22)
project(CPPActressMASHeaderCheck CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if (NOT CAM_CORE_SOURCE)
	message(FATAL_ERROR "CAM_CORE_SOURCE: the source folder of CPPActressMAS")
endif()
add_subdirectory(${CAM_CORE_SOURCE} ${CMAKE_CURRENT_BINARY_DIR}/CPPActressMAS EXCLUDE_FROM_ALL)

# One source file per header of p_tree (include or src), in the object library p_library linked to p_core
function(cam_check_headers p_tree p_library p_core)
	file(GLOB_RECURSE l_headers RELATIVE ${CAM_CORE_SOURCE}/${p_tree} ${CAM_CORE_SOURCE}/${p_tree}/CPPActressMAS/*.h
		${CAM_CORE_SOURCE}/${p_tree}/CPPActressMAS/*.hpp)
	list(SORT l_headers)
	set(l_sources)
	foreach (l_header IN LISTS l_headers)
		string(MAKE_C_IDENTIFIER "${l_header}" l_name)
		set(l_source ${CMAKE_CURRENT_BINARY_DIR}/headers/${p_tree}/${l_name}.cpp)
		file(CONFIGURE OUTPUT ${l_source} CONTENT "#include <${l_header}>\n")
		list(APPEND l_sources ${l_source})
	endforeach()
	list(LENGTH l_headers l_count)
	if (l_count EQUAL 0)
		message(FATAL_ERROR "header check: no header under ${CAM_CORE_SOURCE}/${p_tree}/CPPActressMAS")
	endif()
	message(STATUS "header check: ${l_count} headers in ${p_tree}")
	add_library(${p_library} OBJECT ${l_sources})
	target_link_libraries(${p_library} PRIVATE ${p_core})
	target_compile_definitions(${p_library} PRIVATE _LIBCPP_REMOVE_TRANSITIVE_INCLUDES)
endfunction()

cam_check_headers(include header_check CPPActressMAS::CPPActressMAS)
cam_check_headers(src header_check_internal cam_core_internal)

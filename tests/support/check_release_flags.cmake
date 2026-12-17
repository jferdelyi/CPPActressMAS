# Checks the options CMake gives the core in each configuration, without building anything:
# cmake -DCAM_ROOT=<source folder> -DCAM_WORK=<scratch folder> -DCAM_CC=<C compiler> -DCAM_CXX=<C++ compiler>
#       -DCAM_GENERATOR=<generator> -P check_release_flags.cmake
#
# The core is configured in CAM_WORK with the compilers of the build, by a generator that writes the options as command
# lines (that of the build when it is Ninja or a Makefile generator, Ninja otherwise; under Windows, Ninja finds MSVC in
# its developer environment, which tests/run.ps1 opens): static, shared, shared with CAM_NATIVE_ARCH; then shared with
# Ninja Multi-Config when ninja is there. Each time, the codemodel of the file API of CMake must hold one library of the
# core, CPPActressMAS, of the type BUILD_SHARED_LIBS asks for, and the options it gets in each configuration are read
# there, with CAM_IPO_SUPPORTED from the cache and the compiler from the toolchains. The Visual Studio and Xcode
# generators are not checked: they turn link-time optimization into a setting of the project (WholeProgramOptimization,
# LLVM_LTO), which the file API does not report; Ninja Multi-Config checks the multi-configuration logic instead.
# Without any generator to check, the test says "skipped". In Release: -march=native exactly when CAM_NATIVE_ARCH asks
# for it and the compiler is GCC or Clang (the option does nothing under MSVC); link-time optimization for the shared
# library when the toolchain supports it, never for the static one, whose objects a program linked without it could not
# read. In every other configuration: neither.
cmake_minimum_required(VERSION 3.22)
if (NOT CAM_ROOT OR NOT CAM_WORK OR NOT CAM_CC OR NOT CAM_CXX OR NOT CAM_GENERATOR)
	message(FATAL_ERROR "usage: cmake -DCAM_ROOT=<source folder> -DCAM_WORK=<scratch folder> -DCAM_CC=<C compiler> "
			"-DCAM_CXX=<C++ compiler> -DCAM_GENERATOR=<generator> -P check_release_flags.cmake")
endif()

set(l_failures)
set(l_checked 0)

# Configures the core in p_folder with the generator p_generator and the options that follow, its codemodel, its cache
# and its toolchains asked from the file API
function(cam_configure p_folder p_generator)
	file(REMOVE_RECURSE "${p_folder}")
	file(WRITE "${p_folder}/.cmake/api/v1/query/codemodel-v2" "")
	file(WRITE "${p_folder}/.cmake/api/v1/query/cache-v2" "")
	file(WRITE "${p_folder}/.cmake/api/v1/query/toolchains-v1" "")
	execute_process(COMMAND ${CMAKE_COMMAND} -S "${CAM_ROOT}" -B "${p_folder}" -G "${p_generator}"
			"-DCMAKE_C_COMPILER=${CAM_CC}" "-DCMAKE_CXX_COMPILER=${CAM_CXX}" -DCAM_BUILD_TESTS=OFF -DBUILD_EXAMPLES=OFF
			-DBUILD_BENCH=OFF -DCAM_TRANSPORT_MQTT=OFF -DCAM_TRANSPORT_ZENOH=OFF -DCAM_TRANSPORT_ACTRESSMAS=OFF
			-DCAM_ADAPTER_REST=OFF ${ARGN}
			RESULT_VARIABLE l_result OUTPUT_VARIABLE l_output ERROR_VARIABLE l_error)
	if (NOT l_result EQUAL 0)
		message(FATAL_ERROR "release flags: configuration in ${p_folder} failed\n${l_output}${l_error}")
	endif()
endfunction()

# The reply of the file API in p_folder: p_codemodel, p_cache and p_toolchains receive the paths of its codemodel, cache
# and toolchains objects
function(cam_reply p_folder p_codemodel p_cache p_toolchains)
	set(l_reply "${p_folder}/.cmake/api/v1/reply")
	file(GLOB l_indexes "${l_reply}/index-*.json")
	if (NOT l_indexes)
		message(FATAL_ERROR "release flags: no reply of the file API in ${p_folder}")
	endif()
	list(SORT l_indexes)
	list(GET l_indexes -1 l_index)
	file(READ "${l_index}" l_json)
	string(JSON l_count LENGTH "${l_json}" objects)
	math(EXPR l_last "${l_count} - 1")
	foreach (l_at RANGE ${l_last})
		string(JSON l_kind GET "${l_json}" objects ${l_at} kind)
		string(JSON l_file GET "${l_json}" objects ${l_at} jsonFile)
		if (l_kind STREQUAL "codemodel")
			set(${p_codemodel} "${l_reply}/${l_file}" PARENT_SCOPE)
		elseif (l_kind STREQUAL "cache")
			set(${p_cache} "${l_reply}/${l_file}" PARENT_SCOPE)
		elseif (l_kind STREQUAL "toolchains")
			set(${p_toolchains} "${l_reply}/${l_file}" PARENT_SCOPE)
		endif()
	endforeach()
endfunction()

# The value of the cache entry p_name in the cache object p_cache
function(cam_cache_value p_cache p_name p_output)
	file(READ "${p_cache}" l_json)
	string(JSON l_count LENGTH "${l_json}" entries)
	math(EXPR l_last "${l_count} - 1")
	foreach (l_at RANGE ${l_last})
		string(JSON l_name GET "${l_json}" entries ${l_at} name)
		if (l_name STREQUAL p_name)
			string(JSON l_value GET "${l_json}" entries ${l_at} value)
			set(${p_output} "${l_value}" PARENT_SCOPE)
			return()
		endif()
	endforeach()
	message(FATAL_ERROR "release flags: no ${p_name} in the cache")
endfunction()

# The identifier of the C++ compiler (GNU, Clang, AppleClang, MSVC...) in the toolchains object p_toolchains
function(cam_cxx_compiler_id p_toolchains p_output)
	file(READ "${p_toolchains}" l_json)
	string(JSON l_count LENGTH "${l_json}" toolchains)
	math(EXPR l_last "${l_count} - 1")
	foreach (l_at RANGE ${l_last})
		string(JSON l_language GET "${l_json}" toolchains ${l_at} language)
		if (l_language STREQUAL "CXX")
			string(JSON l_id GET "${l_json}" toolchains ${l_at} compiler id)
			set(${p_output} "${l_id}" PARENT_SCOPE)
			return()
		endif()
	endforeach()
	message(FATAL_ERROR "release flags: no C++ compiler in the toolchains")
endfunction()

# The compile options of the target described by p_target_json (a target object of the codemodel), in p_output
function(cam_target_options p_target_json p_output)
	set(l_options)
	string(JSON l_groups ERROR_VARIABLE l_error LENGTH "${p_target_json}" compileGroups)
	if (l_error OR l_groups EQUAL 0)
		set(${p_output} "" PARENT_SCOPE)
		return()
	endif()
	math(EXPR l_last_group "${l_groups} - 1")
	foreach (l_g RANGE ${l_last_group})
		string(JSON l_count ERROR_VARIABLE l_error LENGTH "${p_target_json}" compileGroups ${l_g} compileCommandFragments)
		if (l_error OR l_count EQUAL 0)
			continue()
		endif()
		math(EXPR l_last_fragment "${l_count} - 1")
		foreach (l_f RANGE ${l_last_fragment})
			string(JSON l_fragment GET "${p_target_json}" compileGroups ${l_g} compileCommandFragments ${l_f} fragment)
			string(APPEND l_options " ${l_fragment}")
		endforeach()
	endforeach()
	set(${p_output} "${l_options} " PARENT_SCOPE)
endfunction()

# Configures in p_folder with p_generator and the options that follow, then checks the library of the core in every
# configuration of the codemodel: one library, of the type p_type (STATIC_LIBRARY, SHARED_LIBRARY); p_native says
# whether CAM_NATIVE_ARCH is on
function(cam_step p_what p_folder p_generator p_type p_native)
	cam_configure("${p_folder}" "${p_generator}" ${ARGN})
	cam_reply("${p_folder}" l_codemodel l_cache l_toolchains)
	cam_cache_value("${l_cache}" CAM_IPO_SUPPORTED l_ipo)
	cam_cxx_compiler_id("${l_toolchains}" l_compiler)
	get_filename_component(l_reply "${l_codemodel}" DIRECTORY)
	file(READ "${l_codemodel}" l_json)
	set(l_found ${l_failures})
	set(l_count_checked ${l_checked})
	string(JSON l_configurations LENGTH "${l_json}" configurations)
	math(EXPR l_last_configuration "${l_configurations} - 1")
	foreach (l_c RANGE ${l_last_configuration})
		string(JSON l_config GET "${l_json}" configurations ${l_c} name)
		string(JSON l_targets LENGTH "${l_json}" configurations ${l_c} targets)
		math(EXPR l_last_target "${l_targets} - 1")
		set(l_libraries 0)
		foreach (l_t RANGE ${l_last_target})
			string(JSON l_name GET "${l_json}" configurations ${l_c} targets ${l_t} name)
			string(JSON l_file GET "${l_json}" configurations ${l_c} targets ${l_t} jsonFile)
			file(READ "${l_reply}/${l_file}" l_target)
			# A library of the core: a target compiled from its sources
			string(FIND "${l_target}" "CPPActressMAS/Environment.cpp\"" l_core_source)
			if (l_core_source EQUAL -1)
				continue()
			endif()
			math(EXPR l_libraries "${l_libraries} + 1")
			string(JSON l_type GET "${l_target}" type)
			set(l_where "${p_what}, ${l_config}, ${l_name}")
			if (NOT l_name STREQUAL "CPPActressMAS" OR NOT l_type STREQUAL p_type)
				list(APPEND l_found "${l_where}: ${l_type}, the core expected as CPPActressMAS, ${p_type}")
				continue()
			endif()
			cam_target_options("${l_target}" l_options)
			if (l_options STREQUAL "")
				list(APPEND l_found "${l_where}: no compile options found")
				continue()
			endif()
			# What this library must have in this configuration, and what it has
			set(l_want_native FALSE)
			set(l_want_lto FALSE)
			if (l_config STREQUAL "Release")
				if (l_compiler MATCHES "Clang|GNU")
					set(l_want_native ${p_native})
				endif()
				if (l_ipo AND l_type STREQUAL "SHARED_LIBRARY")
					set(l_want_lto TRUE)
				endif()
			endif()
			set(l_native FALSE)
			if (l_options MATCHES " -march=native ")
				set(l_native TRUE)
			endif()
			set(l_lto FALSE)
			if (l_options MATCHES " (-flto[^ ]*|/GL) ")
				set(l_lto TRUE)
			endif()
			if (NOT l_native STREQUAL l_want_native)
				list(APPEND l_found "${l_where}: -march=native expected ${l_want_native}, found ${l_native}")
			endif()
			if (NOT l_lto STREQUAL l_want_lto)
				list(APPEND l_found "${l_where}: link-time optimization expected ${l_want_lto}, found ${l_lto}")
			endif()
			math(EXPR l_count_checked "${l_count_checked} + 1")
		endforeach()
		if (NOT l_libraries EQUAL 1)
			list(APPEND l_found "${p_what}, ${l_config}: ${l_libraries} libraries of the core found, 1 expected")
		endif()
	endforeach()
	set(l_failures ${l_found} PARENT_SCOPE)
	set(l_checked ${l_count_checked} PARENT_SCOPE)
endfunction()

# The generators checked: a single configuration (that of the build, or Ninja), then Ninja Multi-Config
find_program(l_ninja ninja)
set(l_single)
if (CAM_GENERATOR MATCHES "^(Ninja|Unix Makefiles|NMake Makefiles|MinGW Makefiles)$")
	set(l_single "${CAM_GENERATOR}")
elseif (l_ninja)
	set(l_single Ninja)
endif()
if (l_single)
	cam_step("${l_single}, static" "${CAM_WORK}/static" "${l_single}" STATIC_LIBRARY FALSE -DCMAKE_BUILD_TYPE=Release
			-DBUILD_SHARED_LIBS=OFF)
	cam_step("${l_single}, shared" "${CAM_WORK}/shared" "${l_single}" SHARED_LIBRARY FALSE -DCMAKE_BUILD_TYPE=Release
			-DBUILD_SHARED_LIBS=ON)
	cam_step("${l_single}, shared, CAM_NATIVE_ARCH" "${CAM_WORK}/native" "${l_single}" SHARED_LIBRARY TRUE
			-DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=ON -DCAM_NATIVE_ARCH=ON)
endif()
if (l_ninja)
	cam_step("Ninja Multi-Config, shared" "${CAM_WORK}/multi-config" "Ninja Multi-Config" SHARED_LIBRARY FALSE
			-DBUILD_SHARED_LIBS=ON)
endif()
if (l_failures)
	list(JOIN l_failures "\n" l_report)
	message(FATAL_ERROR "release flags: wrong\n${l_report}")
endif()
if (l_checked EQUAL 0)
	message(STATUS "release flags: skipped, no generator writing command lines (${CAM_GENERATOR}, no ninja)")
	return()
endif()
message(STATUS "release flags: ${l_checked} configurations of the core checked")

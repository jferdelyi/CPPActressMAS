# Checks that the folders of the future repositories see the core only through its targets:
# cmake -DCAM_ROOT=<source folder> -P check_boundaries.cmake
#
# transports/ and Examples/ will leave this repository (one repository each). A CMake file of theirs that names
# CMAKE_SOURCE_DIR, or a path of theirs that climbs out of their folder (a CMake path or a quoted #include with ".."),
# reaches the core by a path, and would break once they are apart; one that names cam_core_internal reaches the internal
# headers of the core, which a project outside it never sees: each one is reported, and the check fails. While
# they are folders of this project, none calls cmake_minimum_required, which would reset the policies of the root
# CMakeLists.txt for its folder (CMP0156: a static core reached twice would be linked twice, the Apple linker warns).
if (NOT CAM_ROOT)
	message(FATAL_ERROR "usage: cmake -DCAM_ROOT=<source folder> -P check_boundaries.cmake")
endif()
get_filename_component(CAM_ROOT "${CAM_ROOT}" ABSOLUTE)

set(l_crossings)
set(l_checked 0)

# A path that climbs out of the folder p_folder, written in the file p_file: reported with its text. With p_exists, a
# path that stays in the folder must name a file there too: a quoted #include that finds nothing beside it is looked up
# in the include paths, which may lead out of the folder.
function(cam_check_path p_folder p_file p_path p_exists)
	get_filename_component(l_directory "${p_file}" DIRECTORY)
	get_filename_component(l_target "${p_path}" ABSOLUTE BASE_DIR "${l_directory}")
	file(RELATIVE_PATH l_shown "${CAM_ROOT}" "${p_file}")
	string(FIND "${l_target}/" "${p_folder}/" l_at)
	if (NOT l_at EQUAL 0)
		set(l_crossings ${l_crossings} "${l_shown}: ${p_path} climbs out of its folder" PARENT_SCOPE)
	elseif (p_exists AND NOT EXISTS "${l_target}")
		set(l_crossings ${l_crossings} "${l_shown}: ${p_path} names no file of its folder" PARENT_SCOPE)
	endif()
endfunction()

foreach (l_name IN ITEMS transports Examples)
	set(l_folder "${CAM_ROOT}/${l_name}")
	if (NOT IS_DIRECTORY "${l_folder}")
		continue()
	endif()
	# Their CMake files: no CMAKE_SOURCE_DIR, no path that climbs out
	file(GLOB_RECURSE l_files "${l_folder}/CMakeLists.txt" "${l_folder}/*.cmake")
	foreach (l_file IN LISTS l_files)
		math(EXPR l_checked "${l_checked} + 1")
		file(READ "${l_file}" l_text)
		file(RELATIVE_PATH l_shown "${CAM_ROOT}" "${l_file}")
		if (l_text MATCHES "CMAKE_SOURCE_DIR")
			list(APPEND l_crossings "${l_shown}: names CMAKE_SOURCE_DIR")
		endif()
		if (l_text MATCHES "cam_core_internal")
			list(APPEND l_crossings "${l_shown}: names cam_core_internal, the internal headers of the core")
		endif()
		if (l_text MATCHES "cmake_minimum_required\\(")
			list(APPEND l_crossings "${l_shown}: calls cmake_minimum_required, which resets the policies of the root")
		endif()
		get_filename_component(l_directory "${l_file}" DIRECTORY)
		string(REPLACE "\${CMAKE_CURRENT_LIST_DIR}" "${l_directory}" l_text "${l_text}")
		string(REPLACE "\${CMAKE_CURRENT_SOURCE_DIR}" "${l_directory}" l_text "${l_text}")
		string(REGEX MATCHALL "[^ \t\r\n()\"]*\\.\\./[^ \t\r\n()\"]*" l_paths "${l_text}")
		foreach (l_path IN LISTS l_paths)
			if (NOT l_path MATCHES "\\$\\{")
				cam_check_path("${l_folder}" "${l_file}" "${l_path}" FALSE)
			endif()
		endforeach()
	endforeach()
	# Their C++ files: no quoted #include that climbs out
	file(GLOB_RECURSE l_files "${l_folder}/*.h" "${l_folder}/*.hpp" "${l_folder}/*.cpp")
	foreach (l_file IN LISTS l_files)
		math(EXPR l_checked "${l_checked} + 1")
		file(STRINGS "${l_file}" l_includes REGEX "^[ \t]*#[ \t]*include[ \t]*\"[^\"]*\\.\\./")
		foreach (l_include IN LISTS l_includes)
			string(REGEX REPLACE "^[ \t]*#[ \t]*include[ \t]*\"([^\"]*)\".*" "\\1" l_path "${l_include}")
			cam_check_path("${l_folder}" "${l_file}" "${l_path}" TRUE)
		endforeach()
	endforeach()
endforeach()

if (l_crossings)
	list(JOIN l_crossings "\n" l_report)
	message(FATAL_ERROR "boundaries: crossed\n${l_report}")
endif()
message(STATUS "boundaries: ${l_checked} files checked, none crosses")

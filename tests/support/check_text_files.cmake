# Checks the line endings and the modes of the files that git tracks: cmake -DCAM_ROOT=<source folder> -P check_text_files.cmake
#
# Every text file of the repository is stored with LF line endings (.gitattributes), and only a script (a file that
# starts with "#!") is executable; a shell script of the tests (tests/**/*.sh, Examples/tests/**/*.sh) is, since the CI
# and the docs run it by its path. A file stored with CRLF or mixed line endings, an executable file that is not a
# script, or a shell script of the tests that is not executable, is reported, and the check fails. Outside a git
# checkout (an exported source tree), there is nothing to read: the check is skipped.
if (NOT CAM_ROOT)
	message(FATAL_ERROR "usage: cmake -DCAM_ROOT=<source folder> -P check_text_files.cmake")
endif()
get_filename_component(CAM_ROOT "${CAM_ROOT}" ABSOLUTE)

find_program(l_git git)
if (NOT l_git OR NOT EXISTS "${CAM_ROOT}/.git")
	message(STATUS "text files: skipped (no git checkout in ${CAM_ROOT})")
	return()
endif()

# Reads only: GIT_OPTIONAL_LOCKS=0 keeps git from refreshing the index of the checkout
function(cam_git p_output)
	execute_process(COMMAND ${CMAKE_COMMAND} -E env GIT_OPTIONAL_LOCKS=0 ${l_git} ${ARGN}
		WORKING_DIRECTORY "${CAM_ROOT}" RESULT_VARIABLE l_result OUTPUT_VARIABLE l_output ERROR_VARIABLE l_error)
	if (NOT l_result EQUAL 0)
		message(FATAL_ERROR "text files: git ${ARGN} failed: ${l_error}")
	endif()
	string(REPLACE ";" "\;" l_output "${l_output}")
	string(REPLACE "\n" ";" l_output "${l_output}")
	set(${p_output} "${l_output}" PARENT_SCOPE)
endfunction()

set(l_problems)

# Line endings as git stores them ("i/crlf", "i/mixed"), whatever the checkout turned them into
cam_git(l_lines ls-files --eol)
set(l_checked 0)
foreach (l_line IN LISTS l_lines)
	if (l_line MATCHES "^i/([^ ]*) +w/[^ ]* +attr/[^\t]*\t(.+)$")
		math(EXPR l_checked "${l_checked} + 1")
		if (CMAKE_MATCH_1 STREQUAL "crlf" OR CMAKE_MATCH_1 STREQUAL "mixed")
			list(APPEND l_problems "${CMAKE_MATCH_2}: stored with ${CMAKE_MATCH_1} line endings")
		endif()
	endif()
endforeach()
if (l_checked EQUAL 0)
	message(FATAL_ERROR "text files: git ls-files --eol listed no file")
endif()

# Modes: 100755 only for a script; a shell script of the tests (tests/**/*.sh, Examples/tests/**/*.sh), which the CI and
# the docs run by its path, is 100755 (with core.fileMode false, git stores a new file as 100644 whatever its mode on
# disk)
cam_git(l_lines ls-files --stage)
foreach (l_line IN LISTS l_lines)
	if (l_line MATCHES "^100755 [0-9a-f]+ [0-9]+\t(.+)$")
		set(l_file "${CMAKE_MATCH_1}")
		file(READ "${CAM_ROOT}/${l_file}" l_start LIMIT 2)
		string(SUBSTRING "${l_start}" 0 2 l_start)
		if (NOT l_start STREQUAL "#!")
			list(APPEND l_problems "${l_file}: executable, but not a script")
		endif()
	elseif (l_line MATCHES "^100644 [0-9a-f]+ [0-9]+\t((Examples/)?tests/.+\\.sh)$")
		list(APPEND l_problems "${CMAKE_MATCH_1}: a script of the tests, run by its path, but not executable")
	endif()
endforeach()

if (l_problems)
	list(JOIN l_problems "\n  " l_shown)
	message(FATAL_ERROR "text files: ${l_checked} files read, problems:\n  ${l_shown}")
endif()
message(STATUS "text files: ${l_checked} files read, LF line endings, script modes")

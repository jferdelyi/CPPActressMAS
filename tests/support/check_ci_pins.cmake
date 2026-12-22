# Checks that the workflows of the CI run only what a hash names:
# cmake -DCAM_ROOT=<source folder> -P check_ci_pins.cmake
#
# A tag of an action or of an image can be moved to other content by its publisher: each action is pinned by the
# commit it runs (40 hexadecimal digits, the tag in a comment), and each image that a job starts by the digest of its
# content (@sha256:, 64 hexadecimal digits).
if (NOT CAM_ROOT)
	message(FATAL_ERROR "usage: cmake -DCAM_ROOT=<source folder> -P check_ci_pins.cmake")
endif()
get_filename_component(CAM_ROOT "${CAM_ROOT}" ABSOLUTE)

string(REPEAT "[0-9a-f]" 40 l_commit)
string(REPEAT "[0-9a-f]" 64 l_digest)
file(GLOB l_workflows "${CAM_ROOT}/.github/workflows/*.yml")
set(l_actions 0)
set(l_images 0)
set(l_errors "")
foreach (l_workflow IN LISTS l_workflows)
	get_filename_component(l_name "${l_workflow}" NAME)
	# A command continued on the next line by a backslash is one command
	file(READ "${l_workflow}" l_text)
	string(REGEX REPLACE "\\\\\n[ \t]*" " " l_text "${l_text}")
	string(REPLACE ";" "," l_text "${l_text}")
	string(REPLACE "\n" ";" l_lines "${l_text}")
	foreach (l_line IN LISTS l_lines)
		if (l_line MATCHES "^[ \t-]*uses:[ \t]*([^ \t#]+)")
			set(l_action "${CMAKE_MATCH_1}")
			math(EXPR l_actions "${l_actions} + 1")
			if (NOT l_action MATCHES "@${l_commit}$")
				string(APPEND l_errors "\n  ${l_name}: action ${l_action} is not pinned by a commit")
			endif()
		endif()
		if (l_line MATCHES "(docker|podman) run " OR l_line MATCHES "^[ \t]*(image|container):[ \t]*[^ \t]")
			math(EXPR l_images "${l_images} + 1")
			if (NOT l_line MATCHES "@sha256:${l_digest}")
				string(STRIP "${l_line}" l_line)
				string(APPEND l_errors "\n  ${l_name}: image not pinned by a digest: ${l_line}")
			endif()
		endif()
	endforeach()
endforeach()

# The witnesses: the workflows are read, and the broker of the MQTT job is among the images
if (l_actions EQUAL 0 OR l_images EQUAL 0)
	message(FATAL_ERROR "ci pins: ${l_actions} actions and ${l_images} images found in .github/workflows")
endif()
if (l_errors)
	message(FATAL_ERROR "ci pins:${l_errors}")
endif()
message(STATUS "ci pins: ${l_actions} actions and ${l_images} images, all pinned")

# Checks that the default image of tests/run.sh --linux can build the examples as CMake configures them by default:
# cmake -DCAM_ROOT=<source folder> -P check_linux_image.cmake
#
# The examples that open a window (CAM_EXAMPLES_GUI, on by default) need the X11 and OpenGL development packages, which
# only the image cam-linux-dev:24.04-zenoh-gui has: with another image by default, tests/run.sh --linux fails to
# configure unless CAM_LINUX_IMAGE names that one.
if (NOT CAM_ROOT)
	message(FATAL_ERROR "usage: cmake -DCAM_ROOT=<source folder> -P check_linux_image.cmake")
endif()
get_filename_component(CAM_ROOT "${CAM_ROOT}" ABSOLUTE)

# The default of the option, as Examples/CMakeLists.txt declares it
file(STRINGS "${CAM_ROOT}/Examples/CMakeLists.txt" l_option REGEX "^option\\(CAM_EXAMPLES_GUI .* (ON|OFF)\\)")
if (NOT l_option MATCHES " (ON|OFF)\\)")
	message(FATAL_ERROR "linux image: no option CAM_EXAMPLES_GUI in Examples/CMakeLists.txt")
endif()
set(l_default "${CMAKE_MATCH_1}")

# The default image of run.sh: the value after CAM_LINUX_IMAGE:- where the container starts
file(READ "${CAM_ROOT}/tests/run.sh" l_script)
string(REGEX MATCH "\\$\\{CAM_LINUX_IMAGE:-([^}]+)\\}" l_found "${l_script}")
if (NOT l_found)
	message(FATAL_ERROR "linux image: no default image (CAM_LINUX_IMAGE) in tests/run.sh")
endif()
set(l_image "${CMAKE_MATCH_1}")

if (l_default STREQUAL "ON" AND NOT l_image MATCHES "-gui$")
	message(FATAL_ERROR "linux image: tests/run.sh starts ${l_image} by default, but the examples open windows by "
		"default (CAM_EXAMPLES_GUI ON): the image with the window packages is localhost/cam-linux-dev:24.04-zenoh-gui")
endif()
message(STATUS "linux image: ${l_image}, CAM_EXAMPLES_GUI ${l_default} by default")

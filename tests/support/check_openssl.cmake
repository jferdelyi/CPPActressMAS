# Checks that the MQTT transport builds against each OpenSSL given:
# cmake -DCAM_ROOT=<source folder> -DCAM_WORK=<scratch folder> -DCAM_CC=<C compiler> -DCAM_CXX=<C++ compiler>
#       -DCAM_GENERATOR=<generator> -DCAM_MOSQUITTO_SOURCE=<sources of libmosquitto> -DCAM_CJSON_SOURCE=<sources of cJSON>
#       -P check_openssl.cmake
#
# The OpenSSL installations are the folders that CAM_TEST_OPENSSL_ROOTS names in the environment, separated as in PATH
# (for example /opt/homebrew/opt/openssl@3:/opt/homebrew/opt/openssl@4); without it, the test says "skipped". For each
# one, the project is configured in CAM_WORK with the MQTT transport only and OPENSSL_ROOT_DIR on that folder, from the
# sources of libmosquitto and cJSON that the build running the test already fetched (nothing is downloaded), with the
# warnings as errors as tests/run.sh and the CI configure it. The OpenSSL that CMake finds must be the one given, and the
# example MqttAdapter, which links the transport, its adapter, libmosquitto, cJSON and OpenSSL, must build.
cmake_minimum_required(VERSION 3.22)
if (NOT CAM_ROOT OR NOT CAM_WORK OR NOT CAM_CC OR NOT CAM_CXX OR NOT CAM_GENERATOR OR NOT CAM_MOSQUITTO_SOURCE
		OR NOT CAM_CJSON_SOURCE)
	message(FATAL_ERROR "usage: cmake -DCAM_ROOT=<source folder> -DCAM_WORK=<scratch folder> -DCAM_CC=<C compiler> "
			"-DCAM_CXX=<C++ compiler> -DCAM_GENERATOR=<generator> -DCAM_MOSQUITTO_SOURCE=<sources of libmosquitto> "
			"-DCAM_CJSON_SOURCE=<sources of cJSON> -P check_openssl.cmake")
endif()

if (NOT DEFINED ENV{CAM_TEST_OPENSSL_ROOTS} OR "$ENV{CAM_TEST_OPENSSL_ROOTS}" STREQUAL "")
	message(STATUS "openssl: skipped, no CAM_TEST_OPENSSL_ROOTS in the environment")
	return()
endif()
cmake_path(CONVERT "$ENV{CAM_TEST_OPENSSL_ROOTS}" TO_CMAKE_PATH_LIST l_roots NORMALIZE)

# The logs of each step are written beside its folder
file(MAKE_DIRECTORY "${CAM_WORK}")
set(l_failures)
set(l_checked)
set(l_index 0)
foreach (l_root IN LISTS l_roots)
	math(EXPR l_index "${l_index} + 1")
	if (NOT IS_DIRECTORY "${l_root}")
		list(APPEND l_failures "${l_root}: no such folder")
		continue()
	endif()
	cmake_path(GET l_root FILENAME l_name)
	set(l_folder "${CAM_WORK}/${l_index}-${l_name}")
	file(REMOVE_RECURSE "${l_folder}")
	execute_process(COMMAND ${CMAKE_COMMAND} -S "${CAM_ROOT}" -B "${l_folder}" -G "${CAM_GENERATOR}"
			"-DCMAKE_C_COMPILER=${CAM_CC}" "-DCMAKE_CXX_COMPILER=${CAM_CXX}" -DCMAKE_BUILD_TYPE=Debug
			-DCAM_BUILD_TESTS=OFF -DBUILD_EXAMPLES=ON -DBUILD_BENCH=OFF -DCAM_TRANSPORT_MQTT=ON -DCAM_ADAPTER_MQTT=ON
			-DCAM_TRANSPORT_ZENOH=OFF -DCAM_TRANSPORT_ACTRESSMAS=OFF -DCAM_ADAPTER_REST=OFF -DCMAKE_COMPILE_WARNING_AS_ERROR=ON
			"-DOPENSSL_ROOT_DIR=${l_root}"
			# The windows of the examples off: raylib is not downloaded here, the check builds MqttAdapter alone
			-DCAM_EXAMPLES_GUI=OFF
			"-DFETCHCONTENT_SOURCE_DIR_LIBMOSQUITTO=${CAM_MOSQUITTO_SOURCE}"
			"-DFETCHCONTENT_SOURCE_DIR_CJSON=${CAM_CJSON_SOURCE}" -DFETCHCONTENT_FULLY_DISCONNECTED=ON
			RESULT_VARIABLE l_result OUTPUT_FILE "${l_folder}-configure.log" ERROR_FILE "${l_folder}-configure.log")
	if (NOT l_result EQUAL 0)
		list(APPEND l_failures "${l_root}: configuration failed, ${l_folder}-configure.log")
		continue()
	endif()
	# The OpenSSL found must be the one given, not another of the machine
	file(STRINGS "${l_folder}/CMakeCache.txt" l_include REGEX "^OPENSSL_INCLUDE_DIR:")
	string(REGEX REPLACE "^[^=]*=" "" l_include "${l_include}")
	file(REAL_PATH "${l_root}" l_real_root)
	file(REAL_PATH "${l_include}" l_real_include)
	cmake_path(IS_PREFIX l_real_root "${l_real_include}" NORMALIZE l_inside)
	if (NOT l_inside)
		list(APPEND l_failures "${l_root}: OpenSSL found in ${l_include}")
		continue()
	endif()
	file(STRINGS "${l_include}/openssl/opensslv.h" l_version REGEX "^# *define +OPENSSL_FULL_VERSION_STR ")
	string(REGEX REPLACE "^.*\"([^\"]*)\".*$" "\\1" l_version "${l_version}")
	execute_process(COMMAND ${CMAKE_COMMAND} --build "${l_folder}" --target MqttAdapter --config Debug --parallel
			RESULT_VARIABLE l_result OUTPUT_FILE "${l_folder}-build.log" ERROR_FILE "${l_folder}-build.log")
	if (NOT l_result EQUAL 0)
		file(STRINGS "${l_folder}-build.log" l_errors REGEX "error")
		list(JOIN l_errors "\n" l_errors)
		list(APPEND l_failures "${l_root} (OpenSSL ${l_version}): build failed, ${l_folder}-build.log\n${l_errors}")
		continue()
	endif()
	list(APPEND l_checked "${l_root} (OpenSSL ${l_version})")
endforeach()
if (l_failures)
	list(JOIN l_failures "\n" l_report)
	message(FATAL_ERROR "openssl: wrong\n${l_report}")
endif()
list(JOIN l_checked ", " l_report)
message(STATUS "openssl: the MQTT transport builds against ${l_report}")

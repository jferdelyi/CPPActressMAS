#!/usr/bin/env bash
# Runs the tests of CPPActressMAS by hand, on macOS or Linux: configures and builds a CMake preset, then runs the tests
# of the types given, or all of them. All of them on the debug preset is the whole gate: clippy on tools/ and clang-tidy
# on the library, the transports and the examples (tests/tools/clang-tidy.sh) follow, one line PASS, FAIL or NOT RUN
# each.
#
# Usage: tests/run.sh [--linux [--compiler gcc|clang]] [preset] [type...]
#        tests/run.sh --quick
#   preset    debug (default), release, core, asan, tsan, coverage or bench (CMakePresets.json)
#   type      unit, integration, network, characterization, iso, examples, rust, perf or structure (the CTest labels,
#             tests/README.md)
#   --linux   runs the same in a Linux container of the Podman machine: connection CAM_PODMAN_CONNECTION (cam by
#             default), image CAM_LINUX_IMAGE (localhost/cam-linux-dev:24.04-zenoh-gui by default, the one with the
#             window packages of the examples), build folder build/linux-<compiler>-<preset>, that of cargo
#             build/linux-<compiler>-cargo-target
#   --quick   the checks that build nothing, in a few seconds, one line PASS, FAIL or NOT RUN each: line endings
#             and modes, types of tests, ports, pins of the CI, READMEs, the ratchet of tests/metrics.txt, the
#             mutations of tests/mutations.toml (each still applies), what each commit brings (practices.toml), the format of the
#             C++ (clang-format 23.1.4, the version the CI installs) and of the Rust (rustfmt); fails if one fails
# The network tests skip without their broker: CAM_MQTT_HOST and CAM_MQTT_PORT give it. The perf.vs_csharp tests skip
# without the C# reference of the machine: CAM_BENCH_REFERENCE (tests/bench/README.md).
#
# Examples: tests/run.sh                  every test of the debug preset
#           tests/run.sh asan unit iso    the unit and oracle tests under AddressSanitizer
#           tests/run.sh --linux tsan     every test under ThreadSanitizer, in the Linux container
#           tests/run.sh --quick          the quick gate, before a commit
set -euo pipefail

readonly s_root="$(cd "$(dirname "$0")/.." && pwd)"
readonly s_types="unit integration network characterization iso examples rust perf structure"

l_linux=0
l_quick=0
l_compiler=gcc
l_arguments=()
while [ $# -gt 0 ]; do
	case "$1" in
		--linux) l_linux=1 ;;
		--compiler) l_compiler="${2:?--compiler needs gcc or clang}"; shift ;;
		--quick) l_quick=1 ;;
		-h|--help) sed -n '2,26p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
		-*) echo "unknown option: $1" >&2; exit 2 ;;
		*) l_arguments+=("$1") ;;
	esac
	shift
done

# cam_check <name> <command...>: runs a check and says PASS, FAIL with its errors, or NOT RUN when its tool is not there
# (the command itself, or what the exit code 77 says is missing)
l_failed=0
cam_check() {
	local l_name="$1"
	shift
	if ! command -v "$1" > /dev/null; then
		echo "NOT RUN  $l_name ($1 not found)"
		return
	fi
	local l_output l_code=0
	l_output="$("$@" 2>&1)" || l_code=$?
	if [ "$l_code" = 0 ]; then
		echo "PASS     $l_name"
	elif [ "$l_code" = 77 ]; then
		echo "NOT RUN  $l_name ($(printf '%s\n' "$l_output" | tail -n 1))"
	else
		echo "FAIL     $l_name"
		printf '%s\n' "$l_output" | grep -E 'FAIL|Error|error|wrong|Diff in|NOT APPLIED' | sed 's/^/         /' | head -20 || true
		l_failed=1
	fi
}

# What each commit must bring (practices.toml); 77 when the clone does not hold the commits to read
cam_practices() {
	local l_output l_code=0
	l_output="$(python3 -I tests/tools/practices/practices.py . practices.toml)" || l_code=$?
	printf '%s\n' "$l_output"
	if [ "$l_code" = 0 ] && printf '%s\n' "$l_output" | grep '^NOT RUN  commits'; then
		return 77
	fi
	return "$l_code"
}

# The quick gate: each check of the structure that builds nothing, run where it is, without a CMake build folder
if [ "$l_quick" = 1 ]; then
	cd "$s_root"
	cam_check text_files cmake -DCAM_ROOT=. -P tests/support/check_text_files.cmake
	cam_check test_types cmake -DCAM_ROOT=. -P tests/support/check_test_types.cmake
	cam_check ports cmake -DCAM_ROOT=. -P tests/support/check_ports.cmake
	cam_check ci_pins cmake -DCAM_ROOT=. -P tests/support/check_ci_pins.cmake
	cam_check readme python3 -I tests/support/check_readmes.py .
	cam_check metrics python3 -I tests/support/check_metrics.py .
	# The runner of the mutations reads its list with tomllib, of Python 3.11
	if python3 -I -c 'import tomllib' > /dev/null 2>&1; then
		cam_check mutations python3 -I tests/tools/mutate.py --applies . tests/mutations.toml
		cam_check practices cam_practices
	else
		echo "NOT RUN  mutations (Python 3.11 not found)"
		echo "NOT RUN  practices (Python 3.11 not found)"
	fi
	# The format: every C++ file git tracks or would track, by the first clang-format of the PATH that is of the version
	# the CI installs (another one formats otherwise); the Rust of the workspace of tools/
	l_clang_format=""
	for l_candidate in $(type -ap clang-format); do
		if "$l_candidate" --version | grep -q ' 23\.1\.4'; then
			l_clang_format="$l_candidate"
			break
		fi
	done
	cam_format_cpp() {
		local l_files=() l_file
		while IFS= read -r -d '' l_file; do
			[ -f "$l_file" ] && l_files+=("$l_file")
		done < <(git ls-files -z --cached --others --exclude-standard -- '*.c' '*.cpp' '*.h' '*.hpp')
		"$l_clang_format" --dry-run --Werror "${l_files[@]}"
	}
	if [ -n "$l_clang_format" ]; then
		cam_check format_cpp cam_format_cpp
	else
		echo "NOT RUN  format_cpp (clang-format 23.1.4 not found)"
	fi
	if cargo fmt --version > /dev/null 2>&1; then
		cam_check format_rust cargo fmt --manifest-path tools/Cargo.toml --all --check
	else
		echo "NOT RUN  format_rust (cargo fmt not found)"
	fi
	exit "$l_failed"
fi

l_preset=debug
l_selected=()
if [ ${#l_arguments[@]} -gt 0 ]; then
	l_preset="${l_arguments[0]}"
	l_selected=("${l_arguments[@]:1}")
fi
for l_type in ${l_selected[@]+"${l_selected[@]}"}; do
	case " $s_types " in
		*" $l_type "*) ;;
		*) echo "unknown type: $l_type (types: $s_types)" >&2; exit 2 ;;
	esac
done

if [ "$l_linux" = 1 ]; then
	case "$l_compiler" in
		gcc) l_cc=gcc; l_cxx=g++ ;;
		clang) l_cc=clang; l_cxx=clang++ ;;
		*) echo "unknown compiler: $l_compiler (gcc or clang)" >&2; exit 2 ;;
	esac
	# The C# reference of the perf tests is a file of the host: mounted where the container reads it
	l_reference=()
	if [ -n "${CAM_BENCH_REFERENCE:-}" ]; then
		l_reference=(-v "$CAM_BENCH_REFERENCE:/cam-bench-reference.txt:ro" -e CAM_BENCH_REFERENCE=/cam-bench-reference.txt)
	fi
	exec podman --connection "${CAM_PODMAN_CONNECTION:-cam}" run --rm --pull=never --network=host \
		-e CC="$l_cc" -e CXX="$l_cxx" -e CAM_BUILD_PREFIX="linux-$l_compiler-" \
		-e CARGO_TARGET_DIR="/src/build/linux-$l_compiler-cargo-target" -e CAM_MQTT_HOST -e CAM_MQTT_PORT \
		${l_reference[@]+"${l_reference[@]}"} -v "$s_root:/src" -w /src "${CAM_LINUX_IMAGE:-localhost/cam-linux-dev:24.04-zenoh-gui}" \
		bash tests/run.sh "$l_preset" ${l_selected[@]+"${l_selected[@]}"}
fi

cd "$s_root"
export CMAKE_BUILD_PARALLEL_LEVEL="${CMAKE_BUILD_PARALLEL_LEVEL:-$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)}"
cmake --preset "$l_preset" -DCMAKE_COMPILE_WARNING_AS_ERROR=ON
cmake --build --preset "$l_preset"
if [ ${#l_selected[@]} -eq 0 ]; then
	ctest --preset "$l_preset" || l_failed=1
	# The whole gate: the linters too, as in the CI, on the build that has just been made
	if [ "$l_preset" = debug ]; then
		if cargo clippy --version > /dev/null 2>&1; then
			cam_check clippy cargo clippy --locked --manifest-path tools/Cargo.toml --all-targets
		else
			echo "NOT RUN  clippy (cargo clippy not found)"
		fi
		cam_check clang_tidy env CAM_TIDY_JOBS="${CAM_TIDY_JOBS:-$CMAKE_BUILD_PARALLEL_LEVEL}" tests/tools/clang-tidy.sh
	fi
	exit "$l_failed"
else
	l_labels="$(IFS='|'; echo "${l_selected[*]}")"
	ctest --preset "$l_preset" -L "^($l_labels)\$"
fi

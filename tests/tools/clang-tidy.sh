#!/usr/bin/env bash
# The findings of clang-tidy on the C++ of the repository (.clang-tidy): runs it on each source file of the library, of
# the transports and of the examples that a build folder compiles, then lists the findings and counts them by check. Fails when there is
# one, and when clang-tidy itself fails (a header not found, a crash).
#
# Usage: tests/tools/clang-tidy.sh [build folder]
#   build folder  build/$CAM_BUILD_PREFIX debug by default: a configured build, its compile_commands.json is read
# The first clang-tidy 23 of the PATH, else the one of Homebrew (CLANG_TIDY overrides both): another one has other checks;
# without any, says so and exits 77. CAM_TIDY_JOBS files at once (4 by default). The full output goes to clang-tidy.log
# in the build folder.
set -euo pipefail

readonly s_root="$(cd "$(dirname "$0")/../.." && pwd)"
l_build="${s_root}/build/${CAM_BUILD_PREFIX:-}debug"
while [ $# -gt 0 ]; do
	case "$1" in
		-h|--help) sed -n '2,10p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
		*) l_build="$(cd "$1" && pwd)" ;;
	esac
	shift
done
l_tidy="${CLANG_TIDY:-}"
if [ -z "${l_tidy}" ]; then
	while IFS= read -r l_candidate; do
		if [ -x "${l_candidate}" ] && "${l_candidate}" --version | grep -q 'version 23\.'; then
			l_tidy="${l_candidate}"
			break
		fi
	done < <(
		type -ap clang-tidy
		printf '%s/bin/clang-tidy\n' /opt/homebrew/opt/llvm@23 /opt/homebrew/opt/llvm /usr/local/opt/llvm@23 /usr/local/opt/llvm
	)
fi
if [ -z "${l_tidy}" ]; then
	echo "clang-tidy 23 not found"
	exit 77
fi
# On a Mac, only the compiler of Apple knows the headers of the system without being told
l_headers=()
if [ "$(uname)" = Darwin ]; then
	l_headers=(--extra-arg=-isysroot"$(xcrun --show-sdk-path)" --extra-arg=-isystem/usr/local/include)
fi
# clang does not know this spelling of gcc, and a warning is an error in the CI
readonly l_arguments=(--removed-arg=-Wshadow=local)
readonly l_database="${l_build}/compile_commands.json"
if [ ! -f "${l_database}" ]; then
	echo "no ${l_database}: configure the build first (cmake --preset debug)" >&2
	exit 1
fi
"${l_tidy}" --version | head -n 2

# The source files of the library, of the transports and of the examples, as the build compiles them: not the tests
l_files=()
while IFS= read -r l_file; do
	l_files+=("${l_file}")
done < <(python3 -I -c '
import json, sys
root = sys.argv[2]
for entry in json.load(open(sys.argv[1])):
	path = entry["file"]
	if path.startswith((root + "/src/", root + "/transports/", root + "/Examples/")) and "/tests/" not in path:
		print(path)
' "${l_database}" "${s_root}" | sort -u)
if [ "${#l_files[@]}" = 0 ]; then
	echo "no source file of the library in ${l_database}" >&2
	exit 1
fi

readonly l_log="${l_build}/clang-tidy.log"
l_status=0
printf '%s\0' "${l_files[@]}" \
	| xargs -0 -n 1 -P "${CAM_TIDY_JOBS:-4}" "${l_tidy}" ${l_headers[@]+"${l_headers[@]}"} "${l_arguments[@]}" -p "${l_build}" --quiet > "${l_log}" 2>&1 || l_status=$?

# A finding is reported once by each file that includes its header: each is counted once
l_findings="$(grep -E '^/.*: (warning|error): .*\[[A-Za-z0-9.,_-]+\]$' "${l_log}" | sort -u || true)"
echo "clang-tidy: ${#l_files[@]} files read"
if [ -z "${l_findings}" ]; then
	if [ "${l_status}" != 0 ]; then
		echo "clang-tidy failed; the end of ${l_log}:" >&2
		tail -n 20 "${l_log}" >&2
		exit 1
	fi
	echo "clang-tidy: no finding"
	exit 0
fi
echo "${l_findings}" | sed "s|^${s_root}/||"
echo "clang-tidy: $(echo "${l_findings}" | wc -l | tr -d ' ') findings, by check:"
echo "${l_findings}" | sed -E 's/.*\[([A-Za-z0-9.,_-]+)\]$/\1/; s/,-warnings-as-errors$//' | sort | uniq -c | sort -rn
exit 1

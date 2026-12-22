#!/usr/bin/env bash
# The findings of clang-tidy on the C++ of the repository (.clang-tidy): runs it on each source file of the library and
# of the transports that a build folder compiles, then counts the findings by check. Shows them, fails on none.
#
# Usage: tests/tools/clang-tidy.sh [build folder]
#   build folder  build/$CAM_BUILD_PREFIX debug by default: a configured build, its compile_commands.json is read
# clang-tidy from the PATH (CLANG_TIDY overrides it); CAM_TIDY_JOBS files at once (4 by default). The full output
# goes to clang-tidy.log in the build folder.
set -euo pipefail

readonly s_root="$(cd "$(dirname "$0")/../.." && pwd)"
l_build="${s_root}/build/${CAM_BUILD_PREFIX:-}debug"
while [ $# -gt 0 ]; do
	case "$1" in
		-h|--help) sed -n '2,8p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
		*) l_build="$(cd "$1" && pwd)" ;;
	esac
	shift
done
readonly l_tidy="${CLANG_TIDY:-clang-tidy}"
readonly l_database="${l_build}/compile_commands.json"
if [ ! -f "${l_database}" ]; then
	echo "no ${l_database}: configure the build first (cmake --preset debug)" >&2
	exit 1
fi
"${l_tidy}" --version | head -n 2

# The source files of the library and of the transports, as the build compiles them: neither tests nor examples
l_files=()
while IFS= read -r l_file; do
	l_files+=("${l_file}")
done < <(python3 -I -c '
import json, sys
root = sys.argv[2]
for entry in json.load(open(sys.argv[1])):
	path = entry["file"]
	if path.startswith((root + "/src/", root + "/transports/")) and "/tests/" not in path:
		print(path)
' "${l_database}" "${s_root}" | sort -u)
if [ "${#l_files[@]}" = 0 ]; then
	echo "no source file of the library in ${l_database}" >&2
	exit 1
fi

readonly l_log="${l_build}/clang-tidy.log"
printf '%s\0' "${l_files[@]}" \
	| xargs -0 -n 1 -P "${CAM_TIDY_JOBS:-4}" "${l_tidy}" -p "${l_build}" --quiet > "${l_log}" 2>&1 || true

# A finding is reported once by each file that includes its header: each is counted once
l_findings="$(grep -E '^/.*: (warning|error): .*\[[a-z0-9.,-]+\]$' "${l_log}" | sort -u || true)"
echo "clang-tidy: ${#l_files[@]} files read"
if [ -z "${l_findings}" ]; then
	echo "clang-tidy: no finding"
	exit 0
fi
echo "${l_findings}" | sed "s|^${s_root}/||"
echo "clang-tidy: $(echo "${l_findings}" | wc -l | tr -d ' ') findings, by check:"
echo "${l_findings}" | sed -E 's/.*\[([a-z0-9.,-]+)\]$/\1/' | sort | uniq -c | sort -rn

#!/usr/bin/env bash
# Zenoh for a Linux x86-64 runner of the CI: the release archives of zenoh-c and zenoh-cpp (the version find_package asks
# for), checked against their SHA-256 and unpacked into one prefix, for CMAKE_PREFIX_PATH.
#
# Usage: tests/tools/zenoh-linux.sh <new folder>
set -euo pipefail

readonly s_version=1.7.1
readonly s_c_sha256=7100340ded2115eb7402f5e31d0cffeeef986049d5abc891b50ee4b557236b54
readonly s_cpp_sha256=3fad82774be69b469c612983fab4e5ae27c8e6b0f0283f0cf4d5aec7994ab799
readonly s_site=https://github.com/eclipse-zenoh

l_prefix="${1:?usage: tests/tools/zenoh-linux.sh <new folder>}"
mkdir "${l_prefix}"
l_archives="$(mktemp -d)"
curl -fsSL -o "${l_archives}/zenoh-c.zip" \
	"${s_site}/zenoh-c/releases/download/${s_version}/zenoh-c-${s_version}-x86_64-unknown-linux-gnu-standalone.zip"
curl -fsSL -o "${l_archives}/zenoh-cpp.zip" \
	"${s_site}/zenoh-cpp/releases/download/${s_version}/zenohcpp-${s_version}-standalone.zip"
echo "${s_c_sha256}  ${l_archives}/zenoh-c.zip" | sha256sum -c
echo "${s_cpp_sha256}  ${l_archives}/zenoh-cpp.zip" | sha256sum -c
unzip -q "${l_archives}/zenoh-c.zip" -d "${l_prefix}"
unzip -q -o "${l_archives}/zenoh-cpp.zip" -d "${l_prefix}"

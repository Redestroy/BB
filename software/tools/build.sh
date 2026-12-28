#!/bin/sh
# Builds BB and runs its tests. Extra arguments go to CMake, for example -DBB_MRS_DIR=/path/to/libmrs.
# Uses GCC 11 where it is installed, and at most 2 cores because the Jetson Nano 2GB runs out of memory with more.
set -eu
cd "$(dirname "$0")/.."
build=${BB_BUILD_DIR:-build}
if [ -z "${CXX:-}" ] && command -v g++-11 >/dev/null; then
	CXX=g++-11
	export CXX
fi
cmake -S . -B "$build" "$@"
cmake --build "$build" --parallel "${BB_JOBS:-2}"
cd "$build" && ctest --output-on-failure

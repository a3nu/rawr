#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p ../../../tmp
build=$(mktemp -d ../../../tmp/mfsr-compute.XXXXXXXX)
trap 'rm -rf -- "$build"' EXIT
export TMPDIR="$(realpath "$build")"
flags=(-std=c++20 -O2 -Wall -Wextra -Werror)
for src in Alignment Reference Coverage Collector; do
    "${CXX:-g++}" "${flags[@]}" -c "$src.cpp" -o "$build/$src.o"
done
"${CXX:-g++}" "${flags[@]}" -DCOMPUTE_STRESS compute_test.cpp Compute.cpp memory_test.cpp "$build/"*.o -l:libEGL.so.1 -l:libGLESv2.so.2 -o "$build/compute"
EGL_PLATFORM=surfaceless MESA_SHADER_CACHE_DISABLE=true "$build/compute"
EGL_PLATFORM=surfaceless MESA_SHADER_CACHE_DISABLE=true "$build/compute" stress
"${CXX:-g++}" "${flags[@]}" memory_test.cpp "$build/"*.o -o "$build/memory"
"$build/memory"

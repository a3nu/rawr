#!/usr/bin/env bash
# The GPU's drawing against the CPU's, on Mesa's software renderer.
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p ../../../tmp
export TMPDIR=$(realpath ../../../tmp)
dir=$(mktemp -d "$TMPDIR/draw.XXXXXXXX")
trap 'rm -rf -- "$dir"' EXIT
"${CXX:-g++}" -std=c++20 -O3 -Wall -Wextra -Werror -pthread draw_test.cpp Draw.cpp DrawGpu.cpp Reference.cpp Tint.cpp Alignment.cpp Coverage.cpp -l:libEGL.so.1 -l:libGLESv2.so.2 -o "$dir/test"
EGL_PLATFORM=surfaceless MESA_SHADER_CACHE_DISABLE=true "$dir/test"

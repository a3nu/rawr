#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p ../../../tmp
export TMPDIR=$(realpath ../../../tmp)
dir=$(mktemp -d "$TMPDIR/freeze.XXXXXXXX")
trap 'rm -rf -- "$dir"' EXIT
"${CXX:-g++}" -std=c++20 -O3 -Wall -Wextra -Werror freeze_test.cpp Freeze.cpp Reference.cpp Alignment.cpp Coverage.cpp Deblur.cpp Tint.cpp -l:libEGL.so.1 -l:libGLESv2.so.2 -o "$dir/test"
EGL_PLATFORM=surfaceless MESA_SHADER_CACHE_DISABLE=true "$dir/test"

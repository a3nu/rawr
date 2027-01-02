#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p ../../../tmp
export TMPDIR=$(realpath ../../../tmp)
dir=$(mktemp -d "$TMPDIR/freeze.XXXXXXXX")
trap 'rm -rf -- "$dir"' EXIT
"${CXX:-g++}" -std=c++20 -O3 -Wall -Wextra -Werror freeze_test.cpp Freeze.cpp Reference.cpp Alignment.cpp Coverage.cpp Deblur.cpp Tint.cpp Shoulder.cpp -l:libEGL.so.1 -l:libGLESv2.so.2 -o "$dir/test"
export EGL_PLATFORM=surfaceless MESA_SHADER_CACHE_DISABLE=true LP_NUM_THREADS=1
jobs=()
for part in 0 1 2 3; do "$dir/test" $part >"$dir/$part.log" 2>&1 & jobs+=($!); done
status=0
for part in 0 1 2 3; do wait "${jobs[$part]}" || status=1; cat "$dir/$part.log"; done
exit $status

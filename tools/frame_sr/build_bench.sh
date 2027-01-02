#!/usr/bin/env bash
# Builds the benchmark core for this Linux host. Needs GCC C++20 and the EGL/GLES
# development headers (libegl-dev, libgles-dev). Run from anywhere.
set -euo pipefail
cd "$(dirname "$0")/../.."
c=app/src/main/cpp
m=native/multiframe/merge_mfsr
dir=$PWD/tmp/bench
mkdir -p "$dir"
export TMPDIR=$PWD/tmp
flags=(-std=c++20 -O3 -pthread -Wall -DFRAME_SR_GLES -I"$c" -I"$m" -Itools/frame_sr/bench)
for f in native/*/include; do flags+=(-I"$f"); done
"${CXX:-g++}" "${flags[@]}" tools/frame_sr/bench/{host,FreezeBench}.cpp \
    "$c"/capture/multiframe/frame_sr/FrameSr.cpp "$m"/{Freeze,Draw,DrawGpu,Fringe,Shoulder,Reference,Alignment,Coverage,Deblur,Tint}.cpp \
    -l:libEGL.so.1 -l:libGLESv2.so.2 -o "$dir/bench"
echo "$dir/bench"

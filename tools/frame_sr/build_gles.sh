#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
export TMPDIR=$PWD/tmp
dir=$TMPDIR/s17
m=native/multiframe/merge_mfsr
objs=()
for o in "$dir"/*.o; do
    if [[ "$o" != */FrameSr.cpp.o ]]; then objs+=("$o"); fi
done
g++ @"$dir/args" -DFRAME_SR_GLES -DFRAME_SR_HOST_REPORT tools/frame_sr/replay.cpp \
    app/src/main/cpp/capture/multiframe/frame_sr/FrameSr.cpp "$m/DrawGpu.cpp" "${objs[@]}" \
    -l:libEGL.so.1 -l:libGLESv2.so.2 -o "$dir/replay_gles"

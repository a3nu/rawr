#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p ../../../tmp
export TMPDIR="$(realpath ../../../tmp)" OPENBLAS_NUM_THREADS=1 PYTHONDONTWRITEBYTECODE=1
build=$(mktemp -d "$TMPDIR/budget.XXXXXXXX")
echo "$build"
flags=(-std=c++20 -pthread -O3 -Wall -Wextra -Werror -I.)
sources=(Alignment.cpp Reference.cpp Coverage.cpp)
app=../../../app/src/main/cpp
"${CXX:-g++}" "${flags[@]}" phone_budget.cpp "${sources[@]}" -o "$build/full"
"$build/full" | tee "$build/full.txt"
if [[ -f "$app/capture/multiframe/frame_sr/FrameSr.cpp" ]]; then
    "${CXX:-g++}" "${flags[@]}" -I"$app" bridge_test.cpp "$app/capture/multiframe/frame_sr/FrameSr.cpp" "${sources[@]}" -o "$build/bridge_test"
    "$build/bridge_test" | tee "$build/bridge.txt"
fi
if [[ -n "${1:-}" ]]; then
    for key in {cross,post,return,colour,still,roll,diagonal}3; do
        uv run --no-project python reuse_test.py "$1/$key"
    done | tee "$build/reuse.txt"
fi

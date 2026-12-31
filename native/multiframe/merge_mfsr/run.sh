#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p ../../../tmp
build=$(mktemp -d ../../../tmp/mfsr-stage2.XXXXXXXX)
trap 'rm -rf -- "$build"' EXIT
export TMPDIR="$(realpath "$build")"
flags=(-std=c++20 -Wall -Wextra -Werror -O2)
if [[ ${SANITIZE:-0} == 1 ]]; then
    flags+=(-g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer)
fi
for src in Alignment Reference Coverage Collector Confidence Bracket; do
    "${CXX:-g++}" "${flags[@]}" -c "$src.cpp" -o "$build/$src.o"
done
for test in bracket_guard test alignment_test geometry_test collector_test noise_test joint_guard joint_test confidence_test confidence_holdout holdout detail handheld; do
    "${CXX:-g++}" "${flags[@]}" "$test.cpp" "$build/"*.o -o "$build/$test"
    "$build/$test"
    if [[ "$test" == noise_test ]]; then "$build/$test" --holdout; fi
    if [[ "$test" == detail ]]; then "$build/$test" controls; "$build/$test" fresh scenes; fi
done

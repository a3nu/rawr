#!/usr/bin/env bash
set -eu
cd "$(dirname "$0")/../.."
d=$PWD/tmp/s17
export TMPDIR=$PWD/tmp
g++ @"$d/args" -DreconstructRow=oldRow -Deligible=oldEligible -DoutputSize=oldOutputSize -c "$1" -o "$d/baseline.obj"
g++ @"$d/args" tools/frame_sr/compare.cpp "$d/baseline.obj" "$d"/{Reference,Alignment}.cpp.o -o "$d/compare_rows"
"$d/compare_rows"

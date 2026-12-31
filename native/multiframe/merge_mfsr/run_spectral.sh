#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p ../../../tmp
out=$(mktemp -d ../../../tmp/spectral.XXXXXXXX)
export TMPDIR="$(realpath "$out")"
g++ -O3 -std=c++20 -Wall -Wextra -Werror spectral_fixture.cpp Alignment.cpp Reference.cpp Coverage.cpp -o "$out/gen"
for i in {0..9}; do
    "$out/gen" "$i" >"$out/burst.bin"
    uv run --no-project python spectral.py "$out/burst.bin" >"$out/$i.csv"
done
rm "$out/burst.bin"
(head -1 "$out/0.csv"; tail -q -n+2 "$out"/?.csv) >"$out/all.csv"
uv run --no-project python spectral_report.py "$out/all.csv" | tee "$out/summary.txt"
echo "$out"

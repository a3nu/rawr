#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p ../../../tmp
export TMPDIR="$(realpath ../../../tmp)" OPENBLAS_NUM_THREADS=1 PYTHONDONTWRITEBYTECODE=1
d=$(mktemp -d "$TMPDIR/text.XXXXXXXX")
echo "$d"
g++ -std=c++20 -O3 -Wall -Wextra -Werror text_fixture.cpp Alignment.cpp Coverage.cpp Reference.cpp -o "$d/gen"
for k in {0..3}{0..4}; do
    uv run --no-project python text_chart.py "${k:0:1}" "${k:1}" >"$d/$k.raw"
    "$d/gen" <"$d/$k.raw" >"$d/$k.bin"
    uv run --no-project python text_score.py "$d" "$k" >"$d/$k.csv"
done
(head -1 "$d/00.csv"; tail -q -n+2 "$d"/[01]?.csv) >"$d/all.csv"
(head -1 "$d/20.csv"; tail -q -n+2 "$d"/[23]?.csv) >"$d/hold.csv"
for f in all hold;do uv run --no-project python text_report.py "$d/$f.csv"; done
uv run --no-project python text_view.py "$d" >"$d/Text.html"

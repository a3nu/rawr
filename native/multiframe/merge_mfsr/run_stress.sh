#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p ../../../tmp
export TMPDIR="$(realpath ../../../tmp)" OPENBLAS_NUM_THREADS=1 PYTHONDONTWRITEBYTECODE=1
export d=$(mktemp -d "$TMPDIR/stress.XXXXXXXX")
echo "$d"
g++ -std=c++20 -O3 -Wall -Wextra -Werror text_fixture.cpp Alignment.cpp Coverage.cpp Reference.cpp -o "$d/gen"
if [[ $# -eq 0 ]]; then
    fixtures="$d"
    for k in {2,3}{0..4}; do
        uv run --no-project python text_chart.py "${k:0:1}" "${k:1}" >"$d/$k.raw"
        "$d/gen" <"$d/$k.raw" >"$d/$k.bin"
        uv run --no-project python text_score.py "$d" "$k" >"$d/$k.old"
    done
    (head -1 "$d/20.old"; tail -q -n+2 "$d"/*.old) >"$d/hold.csv"
else
    fixtures=$(realpath "$1")
fi
export fixtures
printf '%s\n' {weave,hair,brick,leaves,motion}{0,1} | xargs -P4 -n1 uv run --no-project python stress_chart.py "$d"
printf '%s\n' {2,3}{0..4} {weave,hair,brick,leaves,motion}{0,1} | xargs -P4 -n1 bash -c 'uv run --no-project python stress_score.py "$d" "$fixtures" "$1" > "$d/$1.csv"' _
uv run --no-project python test_temporal_guard.py
uv run --no-project python stress_report.py "$d" "$fixtures" consensus >"$d/consensus.txt"
uv run --no-project python stress_report.py "$d" "$fixtures" | tee "$d/report.txt"

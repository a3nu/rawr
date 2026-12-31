#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p ../../../tmp
export TMPDIR="$(realpath ../../../tmp)" OPENBLAS_NUM_THREADS=1 PYTHONDONTWRITEBYTECODE=1
s=$(mktemp -d "$TMPDIR/phase.XXXXXXXX")
export s
echo "$s"
uv run --no-project python test_phase_fit.py
g++ -std=c++20 -O3 -Wall -Wextra -Werror text_fixture.cpp Alignment.cpp Coverage.cpp Reference.cpp -o "$s/gen"
keys=( {leaves,brick,bark,colourgrid,night,hair,chirp,weave,motion,jitter,flat}4 )
printf '%s\n' "${keys[@]}" | xargs -P4 -n1 uv run --no-project python stress_chart.py "$s"
printf '%s\n' "${keys[@]}" | xargs -P5 -n1 bash -c 'uv run --no-project python phase_score.py "$s/$1" > "$s/$1.csv"' _
uv run --no-project python phase_report.py "$s" | tee "$s/report.txt"
cp "$s/gen" "$s/early"
extra=( {brick,leaves,motion,jitter,colourgrid,weave}5 )
printf '%s\n' "${extra[@]}" | xargs -P4 -n1 uv run --no-project python stress_chart.py "$s"
printf '%s\n' "${keys[@]}" "${extra[@]}" | xargs -P5 -n1 bash -c 'uv run --no-project python phase_early.py "$s/$1" > "$s/$1.early"' _
uv run --no-project python phase_early_report.py "$s" | tee "$s/early.txt"

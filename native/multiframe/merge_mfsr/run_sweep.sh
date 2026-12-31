#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p ../../../tmp
export TMPDIR="$(realpath ../../../tmp)" OPENBLAS_NUM_THREADS=1 PYTHONDONTWRITEBYTECODE=1
if [[ $# == 0 ]]; then
    log=$(mktemp "$TMPDIR/stage11.XXXXXXXX")
    bash run_stress.sh | tee "$log"
    prior=$(head -1 "$log")
    text="$prior"
else
    prior=$(realpath "$1")
    text=$(realpath "${2:-$1}")
fi
d=$(mktemp -d "$TMPDIR/sweep.XXXXXXXX")
echo "$d"
g++ -std=c++20 -O3 -Wall -Wextra -Werror text_fixture.cpp Alignment.cpp Coverage.cpp Reference.cpp -o "$d/gen"
dev=( {2,3}{0..4} {weave,hair,brick,leaves,motion}{0,1} )
fresh=( {weave,hair,brick,leaves,motion,colourgrid,night,flat,bark,chirp,jitter}{2,3} )
printf '%s\n' "${fresh[@]}" | xargs -P4 -n1 uv run --no-project python stress_chart.py "$d"
printf '%s\n' "${dev[@]}" "${fresh[@]}" | xargs -P4 -n1 uv run --no-project python sweep_cache.py "$d" "$prior" "$text"
printf '%s\n' "${dev[@]}" "${fresh[@]}" | xargs -P4 -n1 uv run --no-project python sweep_eval.py "$d"
for split in dev fresh; do
    uv run --no-project python sweep_report.py "$d" "$prior" "$split" > "$d/$split.txt"
done
uv run --no-project python sweep_support.py "$d" > "$d/support.txt"
uv run --no-project python sweep_view.py "$d" > "$d/Compare.html"
export d prior text
printf '%s\n' "${fresh[@]}" | xargs -P4 -n1 bash -c 'uv run --no-project python sweep_veto.py "$d" "$prior" "$text" "$1" > "$d/$1.veto"' _
uv run --no-project python veto_report.py "$d" > "$d/veto.txt"
printf '%s\n' "${fresh[@]}" | xargs -P4 -n1 bash -c 'uv run --no-project python sweep_veto.py "$d" "$prior" "$text" "$1" strict > "$d/$1.strict"' _
uv run --no-project python veto_report.py "$d" strict > "$d/strict.txt"

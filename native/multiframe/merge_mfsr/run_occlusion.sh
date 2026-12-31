#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p ../../../tmp
export TMPDIR="$(realpath ../../../tmp)" OPENBLAS_NUM_THREADS=1 PYTHONDONTWRITEBYTECODE=1
d=$(mktemp -d "$TMPDIR/occlusion.XXXXXXXX")
export d
echo "$d"
uv run --no-project python -m unittest test_occlusion test_phase_fit test_temporal_guard test_motion_mesh
g++ -std=c++20 -O3 -Wall -Wextra -Werror text_fixture.cpp Alignment.cpp Coverage.cpp Reference.cpp -o "$d/gen"
keys=( {cross,post,return,colour,still,roll,diagonal}{1,2,3} )
printf '%s\n' "${keys[@]}" | xargs -P4 -n1 bash -c '
set -e
uv run --no-project python occlusion_chart.py "$d/$1"
uv run --no-project python occlusion_base.py "$d/$1"
uv run --no-project python occlusion_eval.py "$d/$1" > "$d/$1.csv"' _
uv run --no-project python occlusion_report.py "$d" > "$d/report.txt"
uv run --no-project python occlusion_report.py "$d" validation > "$d/validation.txt"
uv run --no-project python occlusion_view.py "$d" > "$d/Compare.html"

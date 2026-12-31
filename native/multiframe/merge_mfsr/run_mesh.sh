#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p ../../../tmp
export TMPDIR="$(realpath ../../../tmp)" OPENBLAS_NUM_THREADS=1 PYTHONDONTWRITEBYTECODE=1
d=$(mktemp -d "$TMPDIR/mesh.XXXXXXXX")
export d
echo "$d"
uv run --no-project python -m unittest test_phase_fit test_temporal_guard test_motion_mesh
g++ -std=c++20 -O3 -Wall -Wextra -Werror text_fixture.cpp Alignment.cpp Coverage.cpp Reference.cpp -o "$d/mesh"
cp "$d/mesh" "$d/gen"
cp "$d/mesh" "$d/early"
keys=( {panels,slide}{6,7} {leaves,brick,night,weave,colourgrid,jitter,flat,chirp}6 )
printf '%s\n' "${keys[@]}" | xargs -P4 -n1 uv run --no-project python stress_chart.py "$d"
printf '%s\n' "${keys[@]}" | xargs -P4 -n1 bash -c 'uv run --no-project python phase_early.py "$d/$1" > "$d/$1.early" && uv run --no-project python mesh_bench.py "$d/$1" > "$d/$1.csv"' _
uv run --no-project python mesh_report.py "$d" | tee "$d/report.txt"
fresh=( {panels,slide,jitter,weave,night,chirp,brick,colourgrid}8 )
printf '%s\n' "${fresh[@]}" | xargs -P4 -n1 bash -c 'uv run --no-project python stress_chart.py "$d" "$1" && uv run --no-project python phase_early.py "$d/$1" > "$d/$1.early" && uv run --no-project python mesh_bench.py "$d/$1" > "$d/$1.csv"' _
for split in development validation; do
    uv run --no-project python route_report.py "$d" "$split" > "$d/$split.txt"
done
printf '%s\n' "${keys[@]}" "${fresh[@]}" | xargs -P4 -n1 bash -c 'uv run --no-project python verify_route.py "$d/$1" > "$d/$1.check"' _
cat "$d"/*.check > "$d/routes.txt"
uv run --no-project python mesh_policy.py "$d" | tee "$d/exploratory.txt"

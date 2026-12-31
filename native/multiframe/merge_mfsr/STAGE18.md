# RAWR Frame MFSR Stage 18

## Decision

Allow 4–30 attempts where the lens profile permits. Keep 12 for short bursts and offer 24 or 30 for static low-light scenes. A hard 12-frame ceiling was an adapter shortcut. The raw research API accepts 32 and the reconstructed app has a 30-frame maximum in settings, capture service and persistence. No shared Android limits were raised. At 1/8 s, exposure alone takes 1.5, 3 or 3.75 seconds for 12, 24 or 30 shots. Rejected shots, readout and scheduling can add time.

## Matched burst experiment

Each row compares a prefix of the same simulated 32-frame sequence. The 64 sequences cover four motion seeds, 14 and 35 mm at 1/8 s, 230 and 460 mm at 1/16 s and ISO 100, 1600, 6400 and 12800. Exposure per frame is held fixed. Longer sequences collect more total light and take more time. This isolates the practical tradeoff for a fixed shutter. It cannot identify an optimum at equal total exposure. The earlier NIGHT.md experiment with a different reconstruction method and different shutter speeds is separate.

| Frames | Median flat RMSE change vs 12 | Median texture RMSE change vs 12 | Eligible for 2× | Fine-detail passes |
|---:|---:|---:|---:|---:|
|12|0%|0%|48/64|32/64|
|16|−13.70%|−0.53%|48/64|32/64|
|24|−30.50%|−1.26%|48/64|32/64|
|30|−38.50%|−1.41%|49/64|32/64|
|32|−40.31%|−1.69%|49/64|32/64|

The paired median change from 30 to 32 was −3.3% flat and −0.071% texture. Percentages use within-sequence ratios. counts.csv contains every measurement, and report.txt breaks them down by lens. Every candidate aligned in these small 160 × 128 fixtures. These data cannot estimate rejection rates in real handheld photography. In particular the 460 mm group passed only 4/16 and the 14 mm group 0/16 at every count.

The reference always renders six sampled 2× RGB rows, including rows from sequences the support check would reject. Two rows measure RMS error against 12% grey. Four rows compare RGB with the known texture. A fine-detail pass requires the 58-cycle test component to exceed the amplitude floor, reach twice its alias and be within 20 degrees of the expected phase. This is a single frequency test. The eligibility check measures support and phase diversity. Eligibility alone cannot certify detail. No learned model, spectral add-on, exposure mixing or simulated scene motion was used. The sweep ran on the Stage 17 scalar kernel. The Stage 18 fast path was checked separately.

## Code and full-size checks

The new interior loop skips zero-weight narrow contributions and specializes the profiled adaptive case. Borders and other paths retain the original logic. compare.txt reports paired CPU time on 20,736 synthetic pixels across four CFAs, three scales and frame counts 12/30/32. RGB, support, diversity and uncertainty matched. The 12-frame DNG files also matched byte for byte (parity.txt). Full host timings of 79.01 s previously and 77.57 s here had different background load. No dependable end-to-end speedup is established.

Two noiseless 4080 × 3060 BGGR test journals exercise the real 30-frame persistence path. The first spans a finer vertical phase grid. Only 13 frames survived alignment and coverage 0.26474 fell short of the 0.32 threshold for 2×. Replay returned LowSupport with no output. The second cycles the original twelve positions to stress storage and reconstruction. Repeated identical inputs cannot demonstrate added image quality. See repeat.txt for timing and peak process RSS, excluding fixture generation. Host CPU only. No Android dispatch, APK or field validation. Existing exclusions including lens shading maps still apply.

## Reproduce

Use the reconstructed v0.3.6 baseline from Stage 17, before Rexolution. Select stage18-full.patch for a checkout without earlier MFSR work or stage18-only.patch over Stage 17. Check the chosen patch before applying. The cumulative patch was verified against a local Git index of the affected files. Run from the project root with GCC C++20 and uv. Use a fresh output directory for each run.

```bash
git apply --check /path/to/stage18-full.patch && git apply /path/to/stage18-full.patch
bash tools/frame_sr/build.sh
d=$PWD/tmp/s17
export TMPDIR=$PWD/tmp
run=$(mktemp -d tmp/counts.XXXXXX)
g++ @"$d/args" tools/frame_sr/counts.cpp "$d"/{Reference,Alignment,Coverage}.cpp.o -o "$run/sweep"
"$run/sweep" > "$run/counts.csv"
uv run --no-project python tools/frame_sr/report.py "$run/counts.csv"
bash tools/frame_sr/compare.sh /path/to/Stage17Reference.cpp
"$d/replay" fixture30 "$run/weak.job"
"$d/replay" "$run/weak.job" "$run/weak.dng" 4 230 || test $? = 2
test ! -e "$run/weak.dng"
"$d/replay" repeat30 "$run/repeat.job"
"$d/replay" "$run/repeat.job" "$run/repeat.dng" 4 230
uv run --no-project python tools/frame_sr/check_fixture.py "$run/repeat.dng"
```

The two jobs together require about 1.5 GB of disk. The included baseline source is only used by compare.sh. The illustrative menu is separate from app code. The host replay does not automatically change framing if the requested scale fails.

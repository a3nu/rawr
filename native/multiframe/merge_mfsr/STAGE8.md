# Stage 8 • native spectral reconstruction

Research host only. The cumulative patch starts at Git tree
bedd1dff04fa8fd827eef9d2ac2009f212c92e0e. Do not stack over earlier patches.
No camera app changes. Use native/multiframe/merge_mfsr with C++20.
Compile the tools below from that directory after creating ../../../tmp.
Python parity needs NumPy. The three binary inputs come from spectral_fixture
as documented in SPECTRAL.md. Temporary files stay under the repository.

```bash
set -e
mkdir -p ../../../tmp
export TMPDIR=$(realpath ../../../tmp)
d=$(mktemp -d "$TMPDIR/stage8.XXXXXX")
for name in spectral_guard spectral_parity spectral_validation spectral_fixture; do
    g++ -O3 -std=c++20 -Wall -Wextra -Werror "$name.cpp" Spectral.cpp Alignment.cpp Reference.cpp Coverage.cpp -o "$d/$name"
done
"$d/spectral_guard"
for i in 0 4 9; do "$d/spectral_fixture" "$i" >"$d/$i.bin"; done
PYTHONDONTWRITEBYTECODE=1 uv run --no-project python spectral_parity.py "$d/spectral_parity" "$d"/{0,4,9}.bin
"$d/spectral_validation" >"$d/results.csv"
uv run --no-project python spectral_audit.py "$d/results.csv"
```

## Evidence

The C++ reference uses separable direct Fourier transforms, double precision,
four sampling replicas and three ridge fits per quadrant. It matches the
Python combined residual on 442368 sampled pixels (maximum absolute error
5.78e-9 or less). Numerical agreement covers ordinary texture, a moving
strip and zero shake. This only checks the port. It cannot establish
photographic accuracy.

In 128 paired trials the input contains 12 or 32 frames. Reconstruction
uses the existing estimated alignment. Only the evaluator sees the next
two exposures and their true simulated motion paths. It approximates sensor
integration with four subpixel samples at each of 32 times and bilinear
interpolation, rejecting incomplete footprints. The separate ground truth
is the pixel-integrated analytic RGB target. Both tests use one 24 by 24
output tile per trial. Results compare the same native Freeze merge with
and without spectral correction, forced 2x. Seed 20 and 21 change the fine
wave, 22 removes it, 23 uses a strong inter-channel phase change. Each
scene is coupled to one shake trajectory. Counts include correlated bursts.
ISO changes synthetic noise at fixed normalized brightness. Shutters are
1/8 at 14 and 35 mm and 1/16 at 230 and 460 mm.

Median paired RGB RMSE fell 17.882% with 125 wins. Held-out mosaic RMSE
fell 7.469% with 128 wins. The three RGB losses were all at 35 mm in
scene 23. The worst loss was 1.272%. A better mosaic prediction cannot
guarantee correct colour detail. The correction adds the same amount to
each channel. The next priority is independent chroma validation and
testing on non-periodic natural RAW. No device quality claims follow.

## Streaming

SpectralStream.h adds an optional 2x RGGB Freeze path with 50% overlapping
tiles and separable triangular weights. Corrections fade near boundaries.
A 24-row ring of two doubles per output pixel uses 3072000 bytes at 8000
pixels wide, excluding input frames, temporary solver data and the base row.
The guard exercises the stream with constant input, cancellation, missing
profiles and invalid dimensions/counts. Quantitative comparisons above
measure individual tiles before overlap. Full-image seams, actual runtime,
partial occlusions, real sensor noise, 1.5x, GPU and DNG remain unverified.
The reference noise scaling is fixture-specific. This path is disabled by
default and has no mobile performance optimization.

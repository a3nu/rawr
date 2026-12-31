# RAWR Frame MFSR Stage 19

## Scope

Experimental OpenGL ES 3.1 compute backend for the Freeze reconstruction path. The reference CPU implementation remains the default. The host uses Mesa llvmpipe, a software implementation. No mobile GPU timing, Android build, camera dispatch, UI or field validation is included. The baseline is the reconstructed v0.3.6 snapshot used for Stage 18, before Rexolution.

Two compute passes process 128 × 64 output tiles. The first gathers directly from normalized Bayer input using global shifts and local residual meshes. The second computes motion agreement, noise weighting, subpixel diversity, local linear fits and chroma pooling. The host packs shifted source tiles with ten pixels of padding, reads back RGB and support, then projects the selected CFA channel into the DNG mosaic. Alignment and DNG encoding remain on CPU. No learned model is involved.

At 30 frames the main intermediate buffer holds at most 18.75 MiB per tile. The full output candidate uses 16 bytes per pixel, about 190 MiB at 4080 × 3056. These figures exclude the input burst, CPU float planes, other buffers and driver allocations. Tile uploads and synchronous readbacks are intentionally simple. At 12.47 MP and 30 frames the intermediate writes alone total about 30 GB. Measuring actual phone throughput and reducing intermediate traffic are important before adopting this implementation.

## Tests

The small test compares every RGB channel and support value against Stage 18 on synthetic 90 × 70 inputs. It exercises multiple CFA orders, uneven last tiles, displaced frames, local mesh offsets, a moving patch, a rejected frame, a nonzero anchor, varying noise coefficients and 1×, 1.5× and 2× output. The source enforces normalized RMS below 0.0001, peak below 0.002 and support difference below 0.002. These are engineering tolerances for the fixtures. Other scenes can cross floating-point decision boundaries.

The full replay uses the Stage 17 12-frame synthetic BGGR journal. The independent delta tool decodes two lossless DNG payloads and compares each RAW code. Its acceptance limits are one code peak and 0.1 code RMS. The existing TIFF metadata checker validates twelve fixture tags. The 30-frame weak-coverage journal should decline 2× before dispatch. A declined request does not automatically change the framing or create a replacement DNG.

## Reproduction

Use stage19-only.patch on top of Stage 18 or stage19-full.patch on the original snapshot without prior MFSR work. The cumulative patch was applied to a local index of the tracked baseline files and the resulting tree compared to the staged tree. Check the chosen patch against the actual checkout. Use Linux with Bash, GCC C++20, EGL, GLES and uv.

```bash
git apply --check /path/to/stage19-full.patch && git apply /path/to/stage19-full.patch
bash native/multiframe/merge_mfsr/run_freeze.sh
bash tools/frame_sr/build.sh
bash tools/frame_sr/build_gles.sh
export TMPDIR=$PWD/tmp
run=$(mktemp -d tmp/compare.XXXXXX)
d=tmp/s17
"$d/replay" fixture "$run/test.job"
"$d/replay" "$run/test.job" "$run/cpu.dng" 4 230
EGL_PLATFORM=surfaceless "$d/replay_gles" "$run/test.job" "$run/gles.dng" 4 230
g++ -std=c++20 -O2 -Inative/tinydng tools/frame_sr/dng_delta.cpp "$d"/*.c.o -o "$run/delta"
"$run/delta" "$run/cpu.dng" "$run/gles.dng"
uv run --no-project python tools/frame_sr/check_fixture.py "$run/gles.dng"
"$d/replay" fixture30 "$run/weak.job"
EGL_PLATFORM=surfaceless "$d/replay_gles" "$run/weak.job" "$run/weak.dng" 4 230 || test $? = 2
test ! -e "$run/weak.dng"
```

## Integration boundary

Both RAWR_FRAME_SR_PROTOTYPE and RAWR_FRAME_SR_GLES must be enabled for a Debug CMake build to compile the optional GLES code. Setting Request.useGles requires a dedicated current GLES 3.1 context. The host runner creates one with EGL. The Android caller still needs to own its context, handle failures and explicitly retry the CPU path or save the base frame. Invalid or unprofiled input, cancellation, failed dispatch and missing support must never publish partial output. Cancellation is checked between tiles. Existing replay exclusions such as lens shading maps still apply.

## Measured results

All 12 small comparisons passed across 182,700 output pixels plus the cancellation, invalid mesh, missing noise profile and absent support checks. The 30-frame low-coverage replay retained 13 frames and declined 2× as expected. For the full 12-frame 2× test, eight aligned frames produced a 4080 × 3056 DNG. The Stage 18 CPU file and Stage 19 GLES file differed at 3,765 of 12,468,480 Bayer positions. The largest difference was one 12-bit code, with RMS 0.01738 codes. All 12 metadata checks and the writer's own lossless round trip passed. The software GLES run took 95.736 seconds while other checks shared CPU resources. This is a correctness milestone. There is no evidence of a phone speedup yet.

# RAWR Frame MFSR Stage 21

MFSR in the app: a third Merge Algorithm choice which reconstructs from the saved burst and falls back to Rexture.
Behaviour and limits are in [docs/mfsr.md](../../../docs/mfsr.md#in-the-app). Nothing here was run on a phone.

## Changes

- Alignment runs on several threads and accepts a cancel flag.
- The adapter loads one frame at a time, centres its crop in the image area, can write 16-bit codes, and caps output
  at 12.6 MP.
- `FrameSrMerge` runs it on a journaled burst with GLES variant 22 on a context of its own.
- `FrameSrGeometry.h` picks the zoom from the framing and moves sensor geometry, lens shading and lens distortion with
  the crop.
- `MultiframeTuning.mfsr` is appended to the capture journal; older journals read 0.
- The GLES backend and the adapter are now part of every app build (the two CMake options are gone).

## Checks

Linux container, 2026-12-31. GPU work ran on Mesa llvmpipe, a software renderer.

| Check | Result |
| --- | --- |
| Debug APK (`:app:assembleDebug`) | built |
| App unit tests (`:app:testDebugUnitTest`) | pass |
| Host tests (`tests/`) | 90 of 98 pass; the 8 others are the known Linux container failures in docs/handoff.md |
| MFSR tests, `run_freeze.sh` | pass |
| Threaded alignment under ThreadSanitizer | no warnings |
| Replay DNGs, CPU and variant 22 | byte-identical to Stage 19 |
| Loader, image area and code scale against the plain path | `frame_sr_adapter_test` |
| `mergeFrameSr` to DNG at 1×, 1.5×, 2× on the synthetic journal | gain maps and warp written, lossless round trip |

Alignment on a 4-core host at a 2040 × 1528 crop took 4.6 s on one thread and 1.3 s on four for 12 frames, and
12.3 s and 3.5 s for 30. Peak memory of the 12-frame host run was about 350 MB (2×) and 900 MB (1×) above the loaded
input, under the planned 0.7 and 1.35 GB.

## Not verified

- Anything on a phone: photographs, speed with threaded alignment, the EGL context inside the app, memory.
- The JPEG branch: it reuses the single-frame develop, but no test renders it.
- The fallback and the crash marker inside the app.

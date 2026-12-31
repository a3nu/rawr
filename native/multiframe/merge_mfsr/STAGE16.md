# Stage 16 • First Frame SR adapter and processing budget

This package contains two independent source changes. Select either
stage16-only.patch on the Stage 15 research tree or the cumulative research
patch where native/multiframe/merge_mfsr is absent. Then apply the optional
FrameSr-v0.3.6-adapter.patch to the app. The adapter targets the saved
v0.3.6 source archive with its full-burst hot-pixel and release patches
applied. The upstream-stage changes were already represented in the
archive. No live GitHub tree was used. Always check patches before applying.

## Android integration status

The saved MfsrCaptureJob and MfsrCaptureService handle the existing burst
pipeline. Its GPU paths include HDR+ Quality and Rexture. The snapshot
does not contain the later Rexolution code. The existing output adapter
projects the merged data to a CFA for DNG. This prototype converts camera
RGB to the corresponding CFA site in CPU memory, keeping reference sensor
code levels. It discards two reconstructed channels at each location.
The result has not been through a DNG writer or validated in a RAW editor.

FrameSr.h accepts immutable references to real app RawSnapshot objects.
The caller must ensure the same camera, Bayer layout, calibration and
capture mode. The adapter checks stride, dimensions, levels, ISO, duration,
post-RAW boost, alignment support and the 12.5 MP output cap. It supports
4–12 equal-exposure inputs. It returns a failure status without publishing
partial output. Check cancellation between frames and rows. Alignment
itself cannot currently be interrupted. The first implementation uses
a centred crop aligned to the Bayer phase and returns its coordinates.
It intentionally restricts the field of view at 1.5x and 2x. Do not apply
a second composition crop for the same zoom. For 4080 by 3060 at 2x it
uses 2040 by 1528 and produces 4080 by 3056. Sensors over 12.5 MP need
an additional output sizing policy before the bridge will accept most
of them. The adapter is limited to native reference Freeze processing.
The later Python enhancements are separate experiments.

The CMake option RAWR_FRAME_SR_PROTOTYPE defaults off. Enabling it in a
Debug configuration adds an isolated C++20 object target to rawrcam_native.
The app stays C++17. This is a compile hook only. There is no Kotlin option,
capture dispatch, automatic fallback, metadata transform or APK yet.
Android SDK/NDK, CMake and Gradle build tooling were unavailable here.
A Linux C++ compile against real app headers is the current verification.

## Reproduction

From native/multiframe/merge_mfsr run bash run_budget.sh with a C++20
compiler. With the adapter present, both full-size benchmarks run. To
include pixel parity checks pass the absolute Stage 15 fixture directory
from run_occlusion.sh. The reuse test needs uv, NumPy, SciPy and Pillow.
The underlying Stage 15 test uses 96 by 64 inputs. It verifies that a
second pass can be skipped when the entire regional gate is zero and
projection geometry and motion decisions can be shared otherwise.
It does not yet isolate smaller changed regions within a moving tile.

Both CPU benchmarks use synthetic, noiseless, monochrome sinusoidal
textures with subpixel translations. ISO 800 coefficients are supplied
for weighting. Timing excludes input generation, DNG encoding and disk
I/O. Peak RSS is the whole benchmark process. The two runs use different
input formats, output buffers and worker counts. They are not a speedup
comparison. The adapter run shared CPU time with other validation work.
Do not extrapolate these measurements directly to Android.

## Results and next decision

On this host the six-worker reference retained eight of twelve frames
and took 2.32 s for crop and alignment plus 61.91 s for a 12,484,800-pixel
RGB output. Peak RSS was 650 MiB. An initial uncorrelated high-frequency
input gave insufficient coverage and was excluded from this benchmark.
The four-worker app-format adapter test retained eight frames, took
88.57 s and peaked at 469 MiB. Its padded BGGR RAW16 input and output
range checks passed. All 112 paired Stage 15 outputs matched exactly.
32 skipped a second refinement. Fourteen Python unit tests passed.

First target a debug-only saved burst replay with real CFA DNG export.
Validate crop metadata, black levels, white level, lens-shading geometry
and interruption. Then add capture dispatch and UI on one ordinary Bayer
route with explicit fallback. Profile a release-optimized phone build
before considering live use. Compare the current upstream Rexolution
path with this prototype before committing to a separate GPU implementation.
The existing research GLES backend builds alignment pyramids only.

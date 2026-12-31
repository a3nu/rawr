# Stage 15 • Occlusion rejection in Freeze mode

This standalone host experiment was restored from the saved Stage 14
cumulative research patch after workspace cleanup. The full app checkout
was unavailable. No Android implementation or device test is included.
Use only the incremental patch on Stage 14 or the cumulative patch on
the original tree bedd1dff04fa8fd827eef9d2ac2009f212c92e0e with the
research directory absent. Both patches were checked against the restored
sources or a clean directory respectively. The cumulative patch excludes
Stage 10. In native/multiframe/merge_mfsr run bash run_occlusion.sh with
g++ C++20, uv, NumPy, SciPy and Pillow. Results go to the printed directory.
Compare.html works offline with JavaScript enabled.

## Method

Stage 14 means the conservative policy in motion_mesh.py. The C++ fixture
reruns the native merge with its predicted offsets. The new methods work
on the same aligned data, changing iterative RAW refinement only. The
optional weight map in text_refine.py is sampled in reference coordinates.
An observation from an occluded location receives less weight in both the
back-projection and its normalization. The first frame retains full weight.

The weighted method compares three smoothed CFA planes against the first
exposure after alignment. Its tolerance considers noise and edge strength.
Hard discards samples below 0.55 confidence. Fallback blends weighted
refinement toward the native merge in areas of low average support.
Gated uses another check on spatially coherent signed differences. It
requires evidence from at least three non-reference frames before spatial
smoothing. Only affected regions blend toward weighted refinement.
Elsewhere it preserves the original Stage 14 prediction. The prototype
computes both predictions. The benchmark additionally computes hard and
fallback for comparison. No learning, simulator mask or target image is
used to decide which pixels to change.

## Evaluation

Seeds 1 and 2 were used for development. Seed 3 uses new camera movements,
noise and backdrop. It reduces contrast for all moving objects except
the separate colour test. The settings stayed fixed during validation.
Each seed supplies seven scenes, two motion profiles (35 and 230 mm),
and ISO 50, 800, 3200 and 12800. Each 96 by 64 RGGB burst contains
12 frames. Renderings at 1.5x and 2x share a burst. Within a seed some
motion schedules are shared. Treat the measurements as paired descriptive
comparisons. Validation includes 40 moving bursts and 16 controls.

Cross moves diagonally without roll. Post is a thin translating strip.
Return reverses direction. Colour uses a less distinct foreground colour.
Diagonal combines translation and rotation. Still is the translation-only
control. Roll rotates a static scene. Simulated camera roll reaches about
1.6 degrees. The simulator uses reflected borders and a simple optical
blur. No rolling shutter, lens calibration or real-world dynamic range
is modelled. Score the first exposure as the intended Freeze result.
The central 80 by 16 input region includes the subject in the first frame,
its boundary, the area occupied later but initially clear, and background
at least three input pixels from the path. Masks can overlap. RGB RMSE in
the path region is a proxy for ghosting and includes other errors.

CSV scores are absolute. The text reports show median paired percentage
error reductions against Stage 14. Positive means better. Gradient is
brightness gradient RMSE. P99 measures absolute channel error. Wins and
losses use RGB error with a 0.00001 percentage point tie tolerance.
The risk column averages per-frame rejection, separate from the final
regional gate shown in the viewer.

## Results and limits

On the fresh moving set the gated version improved all 80 full crops.
Median RGB error fell 11.783%, subject error 15.925%, boundary error 8.55%
and trail error 9.462%. Background error tied at the median. It worsened
in 20 of 80 crops with a worst increase of 0.007% rounded. Both control
groups tied in every output. Gains fell to 3.233% at ISO 12800. This does
not establish ghost-free output, handheld sharpness or usable latency.
Next verify on real bursts, test short transients and measure a tiled
implementation that skips the second refinement outside changed areas.

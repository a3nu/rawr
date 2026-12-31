# Frame MFSR Stage 6.5 — Joint denoising and resolution

Run from the repository root with a C++20 compiler:

    bash native/multiframe/merge_mfsr/run.sh

Set SANITIZE=1 for ASan/UBSan. The standalone CMake project also exposes
frame_mfsr_test and frame_mfsr_alignment to CTest, and frame_mfsr_holdout
as a separate reporting executable. No app targets are changed.

## API

1. Check eligible() against the actual RAW stream before any composition crop.
   The host tests bypass the 8–16 MP policy using small fixtures.
2. Supply 4–32 chronological Bayer planes, black-subtracted and normalized to
   a common exposure and white level. Keep the backing storage alive.
3. Call alignBurst once with a preferred anchor (default first). It replaces
   supplied shifts and meshes. It skips nonfinite frames and zero-quality inputs.
   On success inspect the nonzero qualities before claiming reconstruction.
   A single surviving frame is possible. False leaves the result unchanged.
4. For each output row call reconstructRow with the returned frames AND anchor.
   Use an estimated noise standard deviation in normalized units. Discard the
   row on failure. The output is linear camera RGB before white balance.

The green pyramid estimates translation by bounded search, then robust
Lucas-Kanade refinement. Ambiguous matches retry at finer resolution.
A grid of residual displacements spaced 32 raw pixels apart compensates
for small deviations. Large local deviations are ignored to avoid tracking
moving subjects. The guide then decides local contributions. It does not
identify objects or guarantee a correct background for all scenes.

Freeze follows the preferred usable observation. Remove uses soft majority
voting per location with anchor fallback on uncertain votes. A persistent
foreground majority can win. Blur averages moving regions with quality
weights and assumes equal durations. It can leave discrete trails.
Support is the sum of temporal weights, not a measure of subpixel diversity.

## Validation

test.cpp covers controlled offsets and the three blend policies.
alignment_test.cpp checks global and local error, shear, moving occlusion,
CFA phases, preferred anchors, invalid input and flat-scene fallback.
holdout.cpp reports every comparison, including losses. It uses ten seeded
continuous RGB scenes integrated over a square pixel aperture with two noise
levels and five burst lengths. Each pair shares the same input, alignment,
Freeze policy and reference grid. Direct reconstruction is compared with
bicubic enlargement of this module's own 1x merge on sampled interior rows.
Positive gain means lower RGB RMSE. Seeds are repeated across settings.
This is not Rexture or a measurement of optical resolution.

## Limits

Scalar host code prioritizes inspection over throughput. No Android capture,
Vulkan, DNG writer, validated scale policy, rolling-shutter model, calibrated
noise model or full-size device validation yet. The algorithm assumes modest
displacement, textured overlap and sufficient static background. A flat,
repeating, badly blurred or sharply rotated scene may reject usable frames
or give a false match. Anchor selection uses the caller’s quality scores and does
not independently evaluate focus. Thresholds are provisional.

## Paired detail validation

Frame count is 4–32 supplied planes inclusive at both API boundaries.
This is a burst-length rule. Occluded pixels may use fewer observations.
No Android control is included. For large estimated shifts the aligner now
also tests a finer-level hypothesis and compares capped residuals on common
overlap. Large errors on periodic targets remain possible.

Build and run just the resolution experiment from this directory:

    mkdir -p ../../../tmp
    g++ -O2 -std=c++20 Reference.cpp Alignment.cpp detail.cpp -o ../../../tmp/detail
    ../../../tmp/detail > ../../../tmp/repeat.csv
    ../../../tmp/detail controls > ../../../tmp/control.csv
    ../../../tmp/detail fresh scenes > ../../../tmp/fresh.csv

Each row represents two monochrome RGGB bursts. The high target has a
horizontal frequency f above 0.5 cycles per raw pixel. Its low twin has
signed frequency f-1. They have identical values on the integer grid and
different values under fractional shifts. The simulator matches contrast
after the square photosite aperture and uses the same noise realization
for both twins. The program asserts bit-identical first frames. For the
still control all frames within one burst have independent noise but no
movement, and the two reconstructed luma projections must agree exactly.

The score projects (R+2G+B)/4 onto the true and competing sinusoids over
96 sensor pixels on five interior rows. Frequencies are integer bins on
this interval. Both twins must meet all of the following provisional tests:

* At least 15% of the target amplitude (0.055) at the correct frequency.
* Correct amplitude at least twice the alias amplitude.
* Absolute phase error no more than 20 degrees.

pair_ok scores the direct output. bicubic_pair_ok uses the identical burst
merged at 1x then enlarged with Catmull-Rom bicubic. All runs use Freeze.
shift_rms is the fine burst global translation RMS in sensor pixels over
retained non-anchor frames. chroma_rms measures false colour on the fine
target as RMS of R-G and B-G. Neither metric is a pass gate. Thresholds
are engineering choices, not an optical resolution standard. Nonzero exit
means a software failure. A low pair pass rate is reported, never hidden.

auto is the repeating-texture suite. grid-auto is a 4x4 half-pixel lattice.
exact and grid-exact replace the automatic warp with truth as diagnostic
controls only. fresh changes frequencies, seeds and registration texture.
blur=1 is a matched contrast stress test with attenuation corresponding to
a one-pixel box on the fine grating only. It is not a full camera shake
simulation. Bursts with shared seeds, scales and lengths are correlated.
Do not interpret these counts as phone hit rates. No lens MTF, rolling
shutter, real colour or device-specific RAW processing is represented.

## Stage 3 handheld reference

The second alignment candidate starts from a bounded finer search. Soft
sharpness weights use relative green gradient energy. They cannot tell
whether every exposure is blurred. The motion guide gives luminance a
larger role than isolated colour differences, so isoluminant motion can
still be missed. Static pixels combine a shared local linear fit and a
low-frequency chroma estimate. Kernel width depends on noise and fractional
shift diversity. It narrows across the guide gradient. Falling diversity
broadens the spatial kernel and pulls the estimate toward the CFA blend.
Blur mode keeps its temporal trail in moving regions.

Call assess(aligned, requested) before allocating output to obtain a
provisional global scale. It checks effective observations and the first
circular moments of x, y and the diagonals. Its thresholds are heuristic.
It can recommend native size for repeated positions or insufficient frames.
This is an optional API. The tests deliberately force each scale to expose
failures. Diversity is not an optical sharpness or motion-blur guarantee.

handheld.cpp evaluates a central 160x128 crop of a simulated 4080x3060
camera with 35 mm equivalent diagonal scaling. The three deterministic
angular paths mix slow drift and faster oscillations, with two illustrative
residual magnitudes (70 and 240 microradians before waveform weighting).
No measured stabilization data is assumed. Exposure integration uses
32 time samples and a square pixel aperture. Capture cadence is the larger
of 1/30 s and the exposure plus 3 ms. Independent additive noise is fixed
at 0.004 of normalized range so shutter can be studied separately from ISO.

Each trial reconstructs three interior rows of a static colour chart.
The target is the sharp reference at the anchor exposure's mean position.
The reported smear is the average within-exposure RMS displacement in
raw pixels. shift_rms covers retained non-anchor frames. detail_ok tests
one grating at (58/96,9/96) cycles per raw pixel against its horizontal
alias, using the same amplitude and phase criteria as detail.cpp. This
single-target check is weaker than the paired test. The chart is repeated
across settings; pass counts are not probabilities. The model excludes
lens MTF, field-dependent distortion, roll, parallax and real OIS control.
The 230 mm condition assumes a physical 230 mm-equivalent field of view,
not a crop enlarged from a shorter lens.

To run only this test, from this directory:

    mkdir -p ../../../tmp
    g++ -O3 -std=c++20 Reference.cpp Alignment.cpp Coverage.cpp handheld.cpp -o ../../../tmp/hand
    ../../../tmp/hand > ../../../tmp/hand.csv

The minimum is four submitted frames. A fallback may have fewer usable
observations. Camera integration, Vulkan and linear DNG remain separate work.

## OIS sensitivity follow-up

Use the same handheld executable with --ois. The original invocation stays
available as a baseline. This paired experiment preserves the projected
centre of each exposure while scaling the within-exposure trajectory around
it to 25% or 50% of the Stage 3 residual. These are sensitivity assumptions,
not measured stabilization efficiencies or an OIS-off comparison. The
idealized model does not simulate actuator travel, resets, or an actual
control loop. Real stabilization can also change the centres.

The angular path is projected into sensor pixels using the effective diagonal
field of view. For the same residual angular movement and image dimensions,
adjacent centre displacement grows linearly with equivalent focal length.
adjacent_shift_rms_px measures consecutive centres; smear_rms_px measures
movement within an exposure. shift_rms is residual registration error.

    ../../../tmp/hand --ois > ../../../tmp/ois.csv

The OIS run fixes burst length at eight to compare matched cases against
the original eight-frame subset. The two output scales share the same burst.

## Stage 4 — RAW field of view and telephoto alignment

Pass Geometry to alignBurst after the preferred frame index. For example, with
a 230 mm equivalent optical module use {230,1} for its full field of view
and {230,2} for a verified 2x in-sensor crop. If the metadata already describes
the effective field of view use {460,1}. With a full-size buffer omit fullRaw.
For a test patch extracted at original sample pitch set fullRaw to the actual
input stream dimensions. Never include DNG crop metadata, framing presets,
digital preview zoom or MFSR output scale. Unknown geometry uses the old path.
Equivalent focal lengths assume diagonal 35 mm equivalence. A crop read out
at half width and half height can leave displacement in raw pixels unchanged.

The ordinary ±6 coarse search remains available. If an assumed 5 mrad angular
excursion would exceed it, evaluate a second coarse candidate, bounded by
32 guide pixels and one third of the shorter guide dimension. The additional
candidate must survive fine alignment, correlate above 0.92 and, if competing
with a valid short solution, reduce capped residual by more than 15%. The
radius is a search budget, not guaranteed recovery. No hard shutter cutoff.
No extrapolation from OIS metadata. No Android profile wiring yet.

From this directory run the standalone CMake test frame_mfsr_geometry with
--full to include 4080x3060 synthetic RAW translations, or use:

    mkdir -p ../../../tmp
    g++ -std=c++20 -O3 Alignment.cpp geometry_test.cpp -o ../../../tmp/geometry
    ../../../tmp/geometry --full

Use the handheld build command above, then compare --legacy-ois with --ois.
Both sweep 14/35/85/170/230/460 mm. The 170 and 460 cases assume 2x ISZ
retaining the same stream resolution as the parent lens. Simulation uses
160x128 centre patches, which limit measurable long translations. The
full-size translation check separately exercises large-displacement search.
The physical Oppo 20x stream size and mode have not been measured here.

## Stage 5 acquisition prototype

Run frame_mfsr_collector with an extra argument to print replay rows.
Columns are strict, attempt, kept, Signal, guide x/y, Reject and End.
The test replays a synthetic path at 125 ms exposure and 150 ms cadence.
Normal selection keeps 11 of 12 attempts. Strict selection keeps 12 of 16
after two soft frames, lost tracking and excess drift. Both retain the
locally occluded ninth frame. These counts exercise policy only. They do
not measure real device timing, detail gain or subject removal.

Use eligible() for the 8–16 MP camera gate before creating a Collector.
The collector also accepts small test fixtures. Feed normalized RAW buffers
in sequence on one worker, using elapsed time from the shutter press.
Strict defaults off, guide on. Blur disables replacement to preserve timing.
Use Maximum frames for normal mode and Target frames for strict mode.
The first accepted frame fixes composition. Optional prime() assumes an
already matched sharp preview. Without it the first valid frame may be soft.
The guide shows where to aim, with warnings at 55% and 85% of the drift
limit. Hide directional feedback on lost tracking. No gyro is required.

Strict allows twice the target attempts. Schedule tick() even if no new
frames arrive. The deadline allows 1 second plus max(34 ms, exposure)
and 40 ms overhead per attempt. A blocked worker cannot preempt an active
alignment. Stop retains frames and cancel discards them. Check mergeable()
before take(). With fewer than four, preserve a usable base if available.
Keep Batch alive while running assess() and reconstructRow(). The caller
is responsible for capture termination, base saving and scale selection.

## Stage 6 memory and compute

Use one active burst per worker. The collector now caches the anchor pyramid
through the last offer, then releases it on end, stop or cancel. The CPU
path remains the default. Set CaptureOptions.device to a worker-owned
Compute instance to run FP32 green extraction and separable low-pass and
decimation passes on GLES 3.1. Create and destroy Compute on a dedicated
current context. One source and two scratch buffers are reused across levels
within an offer. Each level is mapped back for the CPU matcher. Invalid
dimensions, nonfinite results or a backend failure trigger CPU rebuilding.
Alignment search, motion handling and final reconstruction still run on CPU.
Readback and driver allocation costs need profiling before enabling this.

Use streamRows(collector.take(), ...) after assessing scale, passing the
resulting Batch by move when held locally. A synchronous sink consumes each
row before its storage is reused. Returning false stops reconstruction.
With no other owners, the RAW buffers are released on exit, including sink
failure and exceptions. A file writer must abandon any partial output on error.
No Camera2, UI or file writer has been connected.

For one 4000 × 4000 input and 16 accepted frames, the RAW payload is
1,024,000,000 bytes. The three compute buffers request another 96,000,000
bytes per active offer. The 8000 × 8000 output uses one 8000-pixel row
instead of retaining all 64 million Pixel records. The caller must avoid
unbounded queues and retained shared pointers. OS, HAL, preview, allocator
and driver memory are outside these payload figures. Six decimal GB is a
design ceiling for the eventual application, not a guaranteed allocation.

On Linux with the Mesa EGL and GLES runtime libraries, run

    bash native/multiframe/merge_mfsr/run_compute.sh

The parity test covers all four Bayer layouts on small odd and larger even
images, then RGGB at 16 MP. It also checks an injected backend failure,
one anchor build per burst and release after a complete 320 × 256 output.
Separate processes stress both paths with 16 identical synthetic 16 MP
inputs. They use simulated timestamps, stop after two 2× output rows and
report process RSS, Linux peak RSS and elapsed time from the sink's stop
request to function return. This isolates retention and cleanup from full
merge latency. The tests do not establish a device shooting rate.

One Linux host run, decimal MB, with Mesa llvmpipe (LLVM 19.1.7):

| Path | Peak MB | After stop MB | Release ms |
|---|---:|---:|---:|
| CPU | 1102.34 | 14.79 | 28.27 |
| GLES software | 1263.63 | 154.98 | 49.95 |

Maximum observed absolute pyramid difference was zero. These are individual
observations, not latency guarantees. The EGL context was still live at the
last sample. The software renderer cannot measure hardware acceleration.

## Stage 6.5 signal-dependent RAW noise experiment

Pass Noise::fromProfile(actualIso, pairs, exposureScale) to Collector::offer
or set Frame::noise before alignBurst. Use the four shot/read coefficient
pairs corresponding to the actual sensor gain, mode and CFA raster order,
in the same normalized domain as the input. Resolve any black/white level
or CFA origin changes before calling. For a further multiplicative
normalization g, the shot slope scales by g and the read variance by g².
Missing or invalid pairs use the existing scalar sigma. ISO is provenance,
not a cross-camera calibration curve. Camera2 metadata is already read in
the app. No adapter feeds it into this host experiment yet.

The collector subtracts expected green noise from tile gradient energy.
The offline aligner preserves profile metadata but its search and global
sharpness score are unchanged. Fusion estimates local variance from the
broad CFA guide, bounds the motion tolerance, weights the local fit by
relative precision and estimates residual variance with squared normalized
weights. It limits smoothing across texture and blends up to 35% of the
wider aligned guide in regions with little contrast above the noise floor.
These heuristics assume independent noise across frames. Alignment errors,
fixed pattern noise, clipping and remosaic correlations can violate that
assumption. They are not calibrated DNG output noise metadata.

Build noise_test via the standalone CMake target frame_mfsr_noise or run

    g++ -O3 -std=c++20 Reference.cpp Alignment.cpp Coverage.cpp noise_test.cpp -o ../../../tmp/noise
    ../../../tmp/noise
    ../../../tmp/noise --holdout
    ../../../tmp/noise --texture fresh
    ../../../tmp/noise --holdout fresh

The four runs score a textured chart, a flat band with textured surroundings,
and repeats of each with fresh random seeds. The first two cases informed
development. Fresh runs change shift and noise seeds only. Each compares
fixed sigma 0.004 against the profile path with identical registered RAW
data for forced 2× Freeze at 4, 8 and 16 frames. Seven hypothetical gains
span ISO 100–12800 with constant mean signal (0.03 or 0.35), Poisson shot
noise and Gaussian read noise. Green has 40000 electrons at saturation
at ISO 100 and 3 electrons read noise in this toy model. No device-specific
ISO claim is supported. The targets are point sampled and static, without
lens blur, rolling shutter or intra-exposure motion. No strict selection
or scale gating is applied. RGB and chroma RMSE are lower-is-better.
The grating test uses the Stage 6 thresholds. Flat rows mark pass as -1
and response as 0 because there is no grating. Only sampled interior rows
are evaluated. The tests compare against the previous MFSR algorithm,
not a single DNG or Rexture.

## Joint denoising and resolution checkpoint

The adaptive CPU path keeps the ISO stage's luminance reconstruction. For
profiled static regions it pools a wider colour estimate using the existing
12 × 12 sample window and registered frame votes. The extra contribution
is capped at 32%, needs four effective observations and decreases with
estimated texture and disagreement between the two guides. It preserves
(R+2G+B)/4 and skips Blur. That proxy is not colour-managed luminance.
Pooling::Previous reproduces the ISO checkpoint for paired comparisons.
This is an experimental default in the host module only.

Run from this directory with C++20, writing scratch data under repo tmp.

    mkdir -p ../../../tmp
    for name in joint_test joint_guard; do
        g++ -std=c++20 -O3 "$name.cpp" Alignment.cpp Coverage.cpp Reference.cpp -o "../../../tmp/$name"
    done
    ../../../tmp/joint_test > ../../../tmp/joint.csv
    ../../../tmp/joint_test --low-band > ../../../tmp/low.csv
    ../../../tmp/joint_guard > ../../../tmp/guard.csv

The joint chart is a simulated centre crop, not a full phone image.
Each of two paths (75 and 145 microradian scale with 35% residual
within-exposure movement) is tested at 35/170/230/460 mm equivalent,
1/8 and 1/4 s, hypothetical ISO 100/1600/6400/12800 and 8/12 frames. The
shot/read model is the same as noise_test. Each case shares a scene,
exposure, random inputs and CPU alignment across modes. Noise and paths
repeat across settings. The 128 cases are correlated. Scene brightness
is held constant across settings. The 12-frame input extends the 8-frame
one. No measured optics, device OIS, focus errors, clipping, fixed-pattern
noise or depth changes. All scales are forced, irrespective of the global
recommendation. Frame selection is bypassed. No Rexture or AMaZE result.

Each group has one first-frame 5 × 5 Malvar-He-Cutler demosaic (scale 0),
three previous and three adaptive Freeze outputs. Decision 0/1/2 indicates
native/1.5×/2×. Sampling uses 96 native columns and four rows each in
a flat strip and a textured chart after exact area reduction to the
input pixel grid. Luma SD is spatial standard deviation on a constant
patch and includes any artifacts. Chroma RMSE measures R-G and B-G there.
Texture RMSE compares linear RGB against a sharp square-pixel reference.
The fine wave at 58/96 cycles per raw pixel aliases at native sampling.
The low-band control removes that wave and regenerates shot noise.
The box filter and target affect the comparison. These are not MTF50 values.

Response and alias use output-grid projections with amplitudes normalized
to native aperture contrast. At 1.5× and 2× the high wave must reach 15%,
beat its alias by 2× and stay within 20 degrees of expected phase.
A pass of -1 means inapplicable. Low response uses the 37/96 wave.
The guard uses exact alignment, three noise seeds, three gains, and
three contrasts at 0.25 cycles/pixel. Colour 0 projects brightness,
1 projects (R-B)/2. Blend 0/1/2 is Blur/Freeze/Remove. Background error
measures deviation from 0.24 behind a moving rectangle. Anchor error
measures deviation from 0.70 inside its initial location, relevant for
Freeze only. Neither is a target for Blur. Blur must remain identical.

## ISO 12800 and reconstruction width experiment

The default remains Adaptive. The two trial modes are for CPU tests only.
At 1.5× and 2×, NarrowTrial reduces the spatial spread by up to 0.06
input pixels according to local sample diversity. TextureTrial additionally
requires Freeze, profiled noise, at least four effective contributions
and estimated texture variance at least four times residual variance.
The global coverage score is a separate diagnostic. Neither trial changes
the camera app, output dimensions, or 1× kernel.

From this directory, after building the standalone programs as above,
the following commands generate the raw tables for the checkpoint.

    ../../../tmp/joint_test > ../../../tmp/joint.csv
    ../../../tmp/joint_test --probe > ../../../tmp/chart.csv
    ../../../tmp/joint_test --probe low > ../../../tmp/band.csv
    ../../../tmp/joint_test --probe fresh > ../../../tmp/verify.csv
    ../../../tmp/joint_guard > ../../../tmp/joint_guard.csv
    ../../../tmp/joint_guard --texture > ../../../tmp/guard_trial.csv
    ../../../tmp/noise --holdout fresh > ../../../tmp/flat.csv
    ../../../tmp/noise --texture fresh > ../../../tmp/texture.csv
    ../../../tmp/noise --shadow > ../../../tmp/shadow.csv

The probe reuses registered frames. Its narrow column encodes 0 current,
1 NarrowTrial, 2 TextureTrial. Every burst has three rows per output
scale. The fresh chart changes vertical frequencies, phases, noise seeds
and motion paths while retaining the same horizontal test frequencies.
The band control removes the high wave. These are correlated charts,
not independent photographs. Seeds 0 and 1 define the primary set, 2
and 3 the verification set. Both motion magnitudes in the latter use
145 microradians, with distinct trajectories. Exposure and ISO are swept
independently at fixed normalized brightness.

* direct and upsampled compare the actual output and bicubic enlargement
  of the same 1× merge to the analytic target at the enlarged pixel pitch.
* native, box and centre compare 1×, area reduction and cubic centre
  sampling to an analytic target at native pitch. Centre sampling is a
  diagnostic without anti-alias filtering. A lower error here alone is
  insufficient justification for a production resizer.
* ideal_box applies the same area reduction to perfect high-resolution
  target pixels. At 2× the sensor footprints tile exactly. At 1.5×
  they overlap fractional boundaries. Errors do not add linearly.
* luma_sd in the probe is evaluated at output resolution on a flat strip.
  Only compare methods at the same scale. The joint.csv luma_sd uses
  the native grid instead. The above-native detail pass criterion is
  unchanged. Low-band cases report -1 because the test wave is absent.

In guard_trial.csv, adaptive 1 and 3 mean Adaptive and TextureTrial.
The shadow test uses 12 additional noise and translation seeds with 4,
8 and 16 frames each. Old and new here mean Adaptive and TextureTrial
at forced 2×. Signal 0.03 and 0.35 are levels on the same normalized
RAW scale. The noise profile in this experiment is synthetic and known.
There are no actual phone ISO calibrations, no Rexture comparison and
no real-world success-rate estimates in this checkpoint.

## Stage 6.5 confidence and colour experiments

The default remains Adaptive. Confidence.cpp reports local diagnostic
evidence. It never overrides user-requested dimensions or drops RAW frames.
It uses registered 16 × 16 patches, subtracts estimated shot/read noise
from diagonal green differences and a green high-pass residual, and
estimates mean distance to the nearest green measurement over a periodic
cell. It ignores weak or spatially inconsistent inputs. The initial
eligible check requires enough observations, gap at most 0.30 raw pixels,
sufficient texture and bounded motion variation. The exploratory fine()
criterion additionally requires high-pass energy at least half the
difference energy. The ratio was chosen after inspecting the old charts.
Use the separate 56/96 wave test for evaluation. One centre texture
sample compared with two strips is only a proxy for patch reliability.

Compile from this directory with a C++20 compiler. Use the same compiler
and standard library for repeatable pseudorandom distributions.

    mkdir -p ../../../tmp
    for f in confidence_test confidence_holdout; do
        g++ -O3 -std=c++20 "$f.cpp" Confidence.cpp Alignment.cpp Coverage.cpp Reference.cpp -o "../../../tmp/$f"
    done
    ../../../tmp/confidence_test > ../../../tmp/evidence.csv
    ../../../tmp/confidence_holdout > ../../../tmp/holdout.csv

The optional Luma harness uses a separate checkout at revision
e8c353eb446e6e20d5079fadf74e2cedab8a82be. Set LUMA to that checkout.
No Luma sources, trained weights or Android dependencies are bundled.
This harness is excluded from CMake and the app.

    l="$LUMA/engine"
    g++ -std=c++20 -O3 -pthread -I"$l/include" -I"$l/src" luma_compare.cpp \
        "$l/src/align_merge.cpp" "$l/src/filters.cpp" Reference.cpp Alignment.cpp Coverage.cpp -o ../../../tmp/paired
    ../../../tmp/paired --neutral > ../../../tmp/neutral_a.csv
    ../../../tmp/paired --neutral fresh > ../../../tmp/neutral_b.csv
    ../../../tmp/paired --colour > ../../../tmp/colour_a.csv
    ../../../tmp/paired --colour fresh > ../../../tmp/colour_b.csv

Each pair shares clipped 16-bit RGGB inputs, Luma's selected reference
and a truth grid shifted to its exposure centre. Algorithms estimate their
own motion. Luma receives the green noise parameters used by its guide,
Frame receives all four site pairs. White balance and shading gains are
unity. The raw reconstruction functions are forced to 2×. Luma's normal
coverage decision is recreated from its reported gap at the 0.27 threshold.
Frame's separate scale proposal is marked 2 for a double recommendation.
This is not a comparison of complete apps, default processing, runtime,
Android image formats, lens performance or hardware. Sampled texture rows
are evaluated against the pixel-integrated analytic signal. Chroma measures
errors in R-G and B-G. SD is flat-strip brightness noise at 2×. The
highest-frequency wave is neutral only in the neutral cases. Coloured
cases change three channel phases, so the neutral pass metric is disabled.
Each chart uses 160 × 128 patches and the same 128 settings described
above. Changes to shot noise may change random number consumption.

ColourTrial is a research-only alternative. It fits channel-specific local
planes and limits their contribution based on spatial support, fit conditioning
and colour disagreement. This can mistake chromatic aliasing for real detail.
Neither the new confidence test nor ColourTrial is enabled by default.

## Experimental exposure companions for Freeze

The benchmark keeps ISO fixed within each burst. A companion is a separate
RAW observation normalized to the anchor exposure. It never participates in
primary detail reconstruction. Registration caps both guides at 95% of
their shared linear range, then restores the original values for fusion.
Pixels with weak main support are skipped. Short frames must agree in pairs
for recovery near white. Long frames contribute up to 35% in smooth dark
regions, subject to local noise and consistency checks. Corrected RGB can
exceed 1. A production linear DNG would need reserved headroom and verified
white-level and exposure metadata. No Android pipeline changes are included.

Compile from native/multiframe/merge_mfsr and use an empty results directory.

```bash
mkdir -p ../../../tmp/bracket/{original,transient}
out=../../../tmp/bracket
g++ -O3 -std=c++20 -Wall -Wextra -Werror bracket_test.cpp Bracket.cpp Alignment.cpp Coverage.cpp Reference.cpp -o "$out/trial"
for plan in base12 base16 equal17 plus4 split1 swap3 tail2 tail4 early; do
    "$out/trial" "$plan" > "$out/$plan.csv"
done
for plan in plus4 split1 swap3; do
    "$out/trial" "$plan" original > "$out/original/$plan.csv"
done
for plan in plus4 tail4 early; do
    "$out/trial" "$plan" transient > "$out/transient/$plan.csv"
done
```

Copy the supplied summary.py beside the CSV files and run
`uv run --no-project python summary.py`. The original folder uses plain
registration. The transient folder dims the highlight by 0.30 linear units
after 750 ms and scores against its initial appearance. Active 0 on a mixed
plan evaluates just its primary frames at their actual times. Active 1 adds
companions. The caller must budget all frames, including companions, within
the 16-frame limit. For each trial the chart uses two motion trajectories,
35/170/230/460 mm equivalent, 1/8 and 1/4 second, ISO 100/1600/6400/12800,
a simulated 3 ms gap and equal normalized brightness across ISO settings.
A 160 by 128 Bayer patch represents the centre of a 4080 by 3060 sensor.
This benchmark forces 2x for diagnosis, including weak cases that should
use a lower output scale. It samples eight output rows. Texture and
highlights report linear RGB RMSE, shadows report luma RMSE, and motion
reports luma MAE over the moving strip relative to the integrated anchor
subject without shake. The fine-detail test checks one wave's amplitude,
alias and phase. A pass does not certify an entire image. Exposure changes
and photon noise can affect alignment, random draws and blur. These small
synthetic trials cannot validate real stabilization, HAL timing, lens
performance, read noise, full-frame memory consumption or DNG compatibility.

## Stage 7 host collector

The host reference accepts 4 through 32 planes, with the existing default
of eight. CaptureOptions::timeBudgetMs optionally shortens the safety
deadline. A timeout may yield a partial burst. Check Progress::mergeable()
before take(). Set adaptive=true only for an experimental non-strict Freeze
burst. Strict collection keeps the requested target. Blur and Remove do
not use early stopping. The deadline is checked on tick and offer. It
cannot interrupt an in-flight exposure or registration.

The experimental gate checks every four accepted frames beginning at 24.
It requires two consecutive checks with phase coverage at least 0.55,
effective support at least 90% of the count and predicted standard deviation
at 12% grey no higher than 0.003 in normalized units. Missing profiles
disable convergence. This is an estimate based on independent sensor noise
and global registration. It cannot determine whether a local moving object
or an individual fine feature has converged. Keep adaptive disabled by default.

Run the frame_mfsr_adaptive_test CMake target without arguments to emit
pairs.csv. The trial compares fixed 32 attempts and adaptive capture with
identical inputs on the native host reference. The prior Python spectral
postprocess is excluded. Rows sample a synthetic centre crop at forced 2x,
14/35 mm at 1/8 and 230/460 mm at 1/16. ISO is a simulated noise profile
at constant normalized brightness, so compare only within matched pairs.
The 20-frame trial used the same code with the first check at 16.
The memory stress test constructs 32 independent 16 MP float buffers,
streams two output rows then cancels. Its process RSS excludes Android,
HAL allocations, a complete DNG, GPU resources and spectral processing.

# Stage 13 • Subpixel registration and reconstruction

This is host research. No Android path, camera output or app setting changes.
The cumulative patch excludes Stage 10. Apply only the cumulative patch on
tree bedd1dff04fa8fd827eef9d2ac2009f212c92e0e or only stage13-only.patch on
Stage 12. Run bash run_phase.sh in native/multiframe/merge_mfsr. It uses
g++ with C++20, uv, NumPy and SciPy plus the Stage 9 Python dependencies.
The script prints the output directory. Multiple worker processes run in
parallel. Reports and CSV files are included for inspection without a rerun.

## Registration

phase_fit.polish uses the first exposure as reference. For each accepted
frame, retain the alignment mesh and estimate a constant translation
correction. Window the green CFA samples at the current displacement.
Use their cross spectrum in a central frequency band, ignore weak bins,
and fit a robust phase slope twice. Reject corrections of 0.8 sensor
pixels or more. Keep the original frame quality. This assumes a common
translation across a small patch. Local motion, rolling shutter and
large rotations violate that assumption. This prototype cannot be used
as a whole-frame rigid warp on a phone without further testing.

The simulator schedule is reproduced only for scoring and the oracle
diagnostic. The oracle replaces accepted displacements by known camera
translations during refinement. It cannot fix the native base, missing
frames, independent object motion or blur. It is not a quality bound.
Position error is the median Euclidean distance in sensor pixels across
the central 80 by 24 region and accepted non-reference frames, followed
by the median across bursts. Each burst counts once. Flat and moving
cases are excluded from this measure. The value can hide large failures
on repetitive structure, particularly the chirp scene.

## Experiment A • Fixed native merge

Seed 4 covers eleven synthetic scenes, two motion profiles, four ISO
values and two output scales. report.txt compares
methods against both Stage 11 and Stage 12. The original drift mask is
held fixed. Only the iterative reconstruction receives the new geometry.

- stage11 uses three passes of selective refinement with agreement checks.
- stage12 adds the conservative Stage 12 processing.
- phase and phase_12 change translation for the respective pipelines.
- blur adds a symmetric three-tap separable blur of nominal 0.2 sensor
  pixel standard deviation to the forward projection and its transpose.
  This is a fixed approximation, with no device calibration.
- coverage attenuates updates with weak same-colour sample support.
- long doubles the iteration count to six.
- joint and joint_12 combine the four modifications.
- oracle is the diagnostic described above.

## Experiment B • Correct before merging

The C++ fixture optionally reads 12 pairs of estimated offsets per burst.
This is the only change to C++. The Python estimator writes the offsets.
The native reference reconstructs the burst again, retaining the existing
mesh, quality and reference exposure. The motion veto and iterative
processing use the revised alignment. early.txt compares native_phase
against unmodified native output, and early against Stage 12. The latter
comparison includes any effect of recomputing the motion veto. Native
samples use unclipped linear predictions. Refined outputs are bounded.
The script checks the revised geometry and all 176 shared Stage 12 scores.
Seed 5 adds six scenes with new random motion and noise. Its texture
subset is smaller, so do not pool its medians with seed 4.

## Reading the results

CSV values are absolute errors. Report columns are paired median percentage
reductions in linear RGB RMSE, brightness gradient RMSE and 99th percentile
absolute channel error. Experiment A also gives chroma RMSE changes.
Positive is better. The worst column is the smallest paired RGB reduction.
Wins and ties count output cases. Two scales share each burst. Scene seeds
reuse some motion schedules. Texture excludes flat and both moving cases.
These are tiny procedural scenes and simulated noise profiles. No phone
timing, memory, thermal behaviour or optical performance is established.

## Decision

Prioritize early registration with a future confidence check. Do not
enable it unconditionally. Across the first 64 static texture bursts,
median position error fell from 0.2412 to 0.1422 pixels. Against Stage 12,
late correction reduced median RGB error 0.23% with 105 wins in 128.
Early correction reduced it 1.221% with 98 wins. The worst early case
increased error 3.911%. Seed 5 improved 44 of 64 static texture outputs
with a median 1.397% reduction but a worst increase of 4.152%. Both
moving patterns improved in all 64 outputs across both seeds. The two
tests simulate moving stripes only. Do not infer general deghosting.
Dim texture, flat regions and colour stripes still need a fallback.
Fixed blur, coverage damping and six passes individually gave no
positive median improvement over Stage 11 on the texture group.

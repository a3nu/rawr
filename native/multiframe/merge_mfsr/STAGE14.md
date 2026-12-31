# Stage 14 • Confidence fallback and local alignment

This deterministic experiment changes host research code only. The native
C++ fixture accepts six additive mesh offsets per frame. Python estimates
the offsets. No learned component, production change or phone benchmark
is included. Apply only stage14-only.patch on Stage 13 or the cumulative
patch on tree bedd1dff04fa8fd827eef9d2ac2009f212c92e0e. The latter omits
Stage 10. Run bash run_mesh.sh in native/multiframe/merge_mfsr with g++,
C++20, uv and the Stage 9 Python dependencies. The first printed directory
contains all fixtures and reports.

## Compared methods

- Stage 12 retains the native alignment and conservative refinement.
- Stage 13 adds the early green-channel phase correction.
- Confidence attenuates this correction on noisy, weak or strongly
  directional structure. The estimate uses green contrast relative to
  simulated noise and the eigenvalues of the image gradient covariance.
- Local tests three overlapping columns. Each has two vertical fits.
  Five robust translation iterations are allowed. Both fits must agree
  within 0.38 sensor pixels, the combined correction must be at most
  2.8 pixels, and both vertical halves must improve the truncated
  residual by more than 12%. The existing mesh interpolates corrections.
- Selected chooses a single branch from the original RAW and registration
  before the merge. It falls back to Stage 12 with fewer than three
  accepted non-reference frames or very low contrast. Local is eligible
  when at least three frames show a coherent displacement difference
  above 0.9 pixels across opposite edges. Otherwise, stronger scenes use
  Stage 13 and weaker ones use confidence. The separate benchmark computes
  all branches for comparison. verify_route.py verifies that pre-merge
  selection reproduces the exact stored offsets for its chosen branch.

## Test design

The development set has 96 bursts. Seeds 6 and 7 test two vertically
moving textured surfaces divided at x=48. Panels moves the two surfaces
in opposite directions. Slide moves the left one only. Seed 6 adds six
static texture scenes, a blank control and a repeating moving box.
The decision rule was developed after inspecting these results.
Seed 8 tests another 64 bursts using new draws, a shifted seam at x=40
and five static texture scenes plus both split patterns and the box.
The same simulated motion schedules are shared across several scenes.
The generator models a fixed seam, not physical occlusion, rotations,
rolling shutter or fully independent two-dimensional objects.

Each 12-frame 96 by 64 RGGB burst produces two correlated output cases.
The central 80 by 16 sensor area excludes borders. The box uses the
central 36 by 16. Seam scores cover 12 by 16 around the boundary. Left
and right exclude the seam. Smaller error is better in the CSV files.
In the text reports, positive percentages indicate lower error relative
to the named reference. They are medians of paired reductions in linear
RGB RMSE, brightness gradient RMSE and 99th percentile channel error.
Worst is the smallest gain. Count changes within 0.0001% as ties in
development.txt and validation.txt. The original branch audit report.txt
uses 0.000001%. These are pixel comparisons, not visual resolution tests.

## Decision

The preselected rule improved 32 of 32 seed 8 split-scene outputs over
Stage 13, with a median RGB error reduction of 17.506%. Seam error fell
8.477% at the median. However, 13 right-hand crops worsened. The rule
lost up to 17.898% on a static frequency sweep. Unconditional local
alignment also worsened every repeating-box result. Do not ship either.

After examining seed 8, a conservative alternative retained Stage 13
unless the pre-merge test called for local alignment and the patch fits
added over 0.35 sensor pixels on at least two frames. exploratory.txt and
exploratory.csv replay those choices. The labels development and validation
identify the original data splits. Neither is independent evidence for
this later rule. It retained the 32 split-scene gains and matched Stage 13
on all 16 seed 8 box outputs. Two of 80 static texture outputs regressed
by at most 0.527%, the others matched. It also retained the right-hand
crop losses. Validate on new boundary orientations, occlusions and real
RAW bursts before considering native integration.

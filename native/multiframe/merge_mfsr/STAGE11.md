# Stage 11 • Deterministic burst refinement

This is a host experiment only. No Android settings, output formats or
capture paths change. There are no learned coefficients or training steps.
Apply the cumulative patch on tree bedd1dff04fa8fd827eef9d2ac2009f212c92e0e
or apply only the incremental patch over Stage 9 or 10. The cumulative
version omits Stage 10. In native/multiframe/merge_mfsr run
`bash run_stress.sh` with the Stage 9 dependencies. Optionally pass the
absolute Stage 9 fixture directory with the raw, bin and hold.csv files.
Results are written under the temporary directory printed at startup.

The extra step uses final iteration RAW residuals from alternating frames.
It takes the smaller same-sign brightness correction, limits it by local
contrast and noise, and preserves channel differences. Checked compares
registered green samples across three chronological groups of four frames.
It falls back to Stage 9 locally when drift is high or coverage is low.
This veto cannot repair ghosts already present in Stage 9. Pure colour
motion and motion repeating within each group can escape the check.

Scores cover 160 simulated bursts at two scales each. The text and blank
controls reuse Stage 9 seeds 2 and 3. Procedural patterns use two variants
per scene. Motion shifts a striped rectangle by 0, +5 and -4 sensor pixels
across the three groups. Its crop covers the central 36 by 16 sensor pixels.
Other scores use 80 by 16. The two scales are correlated. The same motion
test motivated and evaluated the veto, so independent validation is pending.
No camera frames, calibrated optical transfer function or device timings.

Both reports compare to Stage 9 selective unless labelled base. Positive
gains mean lower error. RGB and p99 are median paired reductions in RGB
RMSE and 99th percentile absolute channel error respectively. Wins and ties
refer to RGB RMSE. Stroke counts are pixels, not characters. See STAGE9.md
for thresholds. Blank counts use an absolute 0.05 mean channel threshold.

## Findings

Compared with Stage 9, checked improved RGB RMSE on all 128 text outputs,
with a median reduction of 6.24%. False stroke pixels fell from 28 to 21
and lost stroke pixels from 705 to 526. Shadow false pixels stayed at 3.
The motion check reduced regressions from 25 to 1 of 32 outputs. Foliage
remains mixed with 16 wins in 32 and a 0.12% median error increase. Eight
blank cases worsened below the reporting threshold. Keep this experimental.

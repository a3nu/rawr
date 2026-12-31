# Stage 12 • Deterministic MFSR method comparison

This host experiment runs 28 alternatives and two baselines. The selected
method is select_half. No model training, external image prior, Android
change or learned component is required.

## Reproduction

Apply only stage12-only.patch over Stage 11 or apply only the cumulative
patch on tree bedd1dff04fa8fd827eef9d2ac2009f212c92e0e. The cumulative
patch omits Stage 10. Run bash run_sweep.sh from native/multiframe/merge_mfsr
with the Stage 9 dependencies and space for several GB of temporary files.
An existing Stage 11 output directory and Stage 9 raw fixture directory
can be passed as arguments in that order. The default regenerates both.
Compare.html works offline with JavaScript enabled.

## Methods

- stage11 uses the chronological veto. stage9 uses selective refinement.
- repeat, mean, harmonic and soft compare alternative rules for combining
  the two groups of RAW residuals. coarse and fine split their spatial bands.
- unsharp and bands test generic and gated contrast enhancement.
- median, wiener, softwave and direction compare brightness noise filters.
- chroma, guided, adaptive and wide compare colour smoothing, brightness
  guidance and residual variance limits.
- smooth, crisp, dual, balanced and guarded combine the filters at different
  strengths and with different motion handling.
- tint reduces correction near strong colour edges. flat_only restricts
  smoothing to areas with low local contrast relative to expected noise.
  light_band restricts the fine RAW residual to brighter areas. restricted
  combines tint and flat_only. select_half, select and select_full add the
  brightness residual with coefficients 0.375, 0.75 and 1.0 respectively.
  The last seven variants apply the chronological veto to all new edits.

## Evaluation

dev repeats 160 Stage 11 bursts. The report checks all 320 Stage 11 output
rows against the prior RGB, tail and stroke scores. Development included
two rounds. The first compared 21 alternatives and two baselines. The
second added seven variants. Conservative select_half was chosen before
examining fresh results to limit the worst regression while reducing both
types of stroke error. The fresh suite has 176 new bursts across 11 scenes.
Two scales per burst share data. ISO settings share the same clean signal
and motion within a scene seed and motion profile. Scenes share simulated
motion schedules. Treat the results as paired descriptive measurements.
Fresh inputs use seeds 2 and 3 of stress_chart.py. No new text is in fresh.

Text, flat fields and motion are excluded from the texture aggregate.
High includes ISO 6400 and above. The moving box shifts every four frames
in motion and every frame in jitter. Flat uses a bright and a dim field.
Colourgrid tests fine chromatic stripes. Chirp varies spatial frequency.
Night is a low-light pattern. Hair, weave, leaves, bark and brick are
procedural proxies. ISO 25600 is a synthetic noise stress test.

The CSV files contain absolute scores. The text tables show median paired
percentage error reductions against Stage 11. Positive is better. RGB is
linear RGB RMSE. Grad is the combined horizontal and vertical brightness
gradient RMSE. Chroma measures red minus green and blue minus green errors.
P99 measures the 99th percentile absolute channel error. WorstRGBpct gives
the minimum paired RGB reduction. Stroke columns count pixels on text
charts only. Error improvements do not establish optical resolution.
This simulation has no device validation, runtime budget or real lens
calibration. Fixed parameters may behave differently on real RAW files.

## Findings and limits

The conservative version improved 190 of 256 fresh texture outputs, tied
four and worsened 62. Median RGB error fell 0.751%, with 0.201% lower
gradient error and 2.207% lower chroma error. Full strength gave 0.767%
lower RGB error with fewer wins and larger worst-case loss. The fresh
foliage improvement was mainly colour fidelity. Median gradient error
increased by 0.058% there. The high ISO aggregate improved by 0.673%.
The no-texture scenes often lacked registration support. Stage 11's veto
covered 87% and 94% of the two flat-field regions on average. The previous
blank charts had registration texture surrounding their centres.

Fresh colour stripes and periodic motion exposed regressions. The two
subsequent veto experiments are exploratory, using these same outputs.
They compare green samples frame by frame and check local colour changes.
Strict uses a smaller blur, wider veto neighbourhood and more sensitive
colour threshold. veto.txt and strict.txt compare each against Stage 11.
Blocked fractions refer to the additional mask alone. Neither experiment
is part of the preselected method or the viewer.

The first veto reduced the median periodic motion penalty to 0.199% but
all 32 cases still regressed. Strict left three losses, 26 ties and three
wins, blocking 99.64% of the region on average. It still lost 24 of 32
colour stripe cases and reduced median texture gain to 0.622%. Keep
Stage 11 as the research reference. Test on real camera bursts before
considering adoption.

# Handheld equal-exposure burst scheduling

Host experiment only. Run bash run_night.sh in native/multiframe/merge_mfsr
on the cumulative tree, using g++, uv, Python and NumPy 2.3.5. Pass the
printed scratch directory to uv run --no-project python night_report.py.
The included raw CSV folder also works directly. Filenames give frame count
and reciprocal shutter duration. The temporary build raises maxFrames to
48. No camera, Android, or production frame limit changes.

The time model is N times exposure plus (N-1) times 3 ms. The 1.533 s
budget fits 6 at 1/4, 12 at 1/8, 23 at 1/16 or 44 at 1/32. Unused time
is idle. Other plans intentionally use more or less time. Real RAW stream
timing, sensor overhead, capture failures and camera pipeline latency can
change these counts. Use actual sensor timestamps for a real planner.

Each cell uses four synthetic paths on two analytic texture charts with
a flat 12% signal strip. Seeds 0 and 1 use scene 0, 10 and 11 use scene 5.
All results use 2x Freeze at ISO 100, 1600, 6400 or 12800. Each burst has
fixed gain. Within each focal length and ISO the photon rate stays constant
across shutter choices. The signal is normalized at the slowest tested
shutter (1/4 for 14, 23 and 35 mm, 1/8 for 85, 170, 230 and 460 mm).
For exposure reduction by a factor k, the normalized Poisson coefficient
is multiplied by k and read variance by k squared. This is a simplified
linear simulation without clipping or quantization. ISO is a model index,
not a characterization of either phone. Cases across ISO and lenses are
not brightness-matched measurements of the same actual camera.

The hand motion uses the existing 32-point path integral and 35% residual
within each exposure. Between-exposure motion is retained. The four
trajectories reuse two shake amplitudes and only one is the gentler one.
Longer bursts sample more of the path. True shifts are never given to the
merger. Simulated patches omit real rolling shutter, OIS saturation,
local subject motion, changing light, calibration and vendor denoising.
The earlier SPECTRAL.md defines the 2x detail check and the experimental
combined method. Only base and combined are evaluated here. Results are
sampled rows, not full images. Charts are correlated across trials.

The report uses 12 at 1/8 as reference throughout. Positive values mean
lower error. Texture uses RGB RMSE, the strip uses flat luminance RMSE.
All percentages are medians of paired changes. Joint wins require strictly
lower errors on both. Check the separate pass count because reducing noise
can reduce RMSE while also erasing texture. All plans are exploratory.

## Design references

- https://research.google/pubs/handheld-mobile-photography-in-very-low-light/
- https://research.google/blog/night-sight-seeing-in-the-dark-on-pixel-phones/
- https://research.google/blog/hdr-with-bracketing-on-pixel-phones/
- https://support.apple.com/en-us/102519
- https://developer.android.com/reference/android/hardware/camera2/params/StreamConfigurationMap

## Findings

With the experimental combined method at 460 mm, 32 at 1/16 passes 14/16
versus 4/16 for 16 at 1/8. Median texture error drops 20.09% but strip
error increases 3.86%. With the unmodified reconstruction both pass 4/16.
This interaction merits further testing. At 230 mm both combined plans
pass 16/16. Across 85 through 460 mm at ISO 12800, 44 at 1/32 doubles
median paired strip error versus 12 at 1/8. At 14 through 35 mm six
quarter-second frames and twelve eighth-second frames score 40 and 39
passes out of 48. Neither result dictates a fixed shutter policy.

Use preview motion and actual RAW cadence to choose an initial exposure,
then stop when additional frames add little trustworthy information.
This automatic decision is a proposal, not part of the patch. The patch
includes the prior research stages. Apply only to Git tree
bedd1dff04fa8fd827eef9d2ac2009f212c92e0e, never over earlier cumulative patches.

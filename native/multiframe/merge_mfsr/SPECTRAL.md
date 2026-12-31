# Equal-exposure MFSR and MFNR experiment

Run bash run_spectral.sh from native/multiframe/merge_mfsr after applying
the cumulative patch to Git tree bedd1dff04fa8fd827eef9d2ac2009f212c92e0e.
Requires g++ with C++20, uv and Python with NumPy (tested 2.3.5).
No Android path is modified by this experiment. Do not stack cumulative patches.

## Design

The existing Adaptive Freeze engine aligns twelve equal exposures and supplies
2x linear RGB rows. The Python prototype uses the same RAW buffers and
estimated mesh offsets. No true positions or chart frequencies enter fusion.
It applies a neutral additive residual equally to R, G and B before clipping.
There is no colour reconstruction improvement implied by this step.

Each 24 by 24 tile is windowed. For a measured frequency the sensor can
confuse four frequencies separated by whole cycles per pixel on each axis.
Fractional translations give these candidates different phases. A regularized
complex least squares fit solves for all four coefficients. The proposed
combination tests agreement between odd and even frames, estimates noise
after inversion, and uses the off-diagonal terms in the sampling matrix's
normalized Gram matrix to estimate unwanted leakage back into other bins.
A separate low-variance branch averages a fitted brightness plane with
the original result. It may erase weak textures. The spectrum treats Bayer
samples as approximate luminance and can confuse colour with detail.

The CSV contains ten outputs from every burst. Base is the actual C++ host
reference. Fit adds the inverse solution. Lucky preferentially weights large
Fourier amplitudes. Agree checks split-half coherence. Joint adds noise
shrinkage. JointStrong increases gain from 0.55 to 1. Guard uses 0.65 plus
local variance, brightness drift and subpixel coverage checks. Cancel adds
leakage subtraction. Dual uses guard and flat denoising. Combined uses cancel
and flat denoising. These are exploratory settings chosen during development.
No claim of originality or optimality is made. Related work includes
https://arxiv.org/abs/1505.02731 and
https://research.google/pubs/handheld-multi-frame-super-resolution/ .

## Results and limits

Each set contains 64 trials with two trajectories, 35/170/230/460 mm,
1/8 and 1/4 s, ISO 100/1600/6400/12800. Scenes 0,1,5,7 form the normal
group of four neutral fine waves with other coloured frequencies present.
Scene 2 removes the probe wave, 3 changes its colour, 4 adds a moving
rectangle, 6 reduces contrast, 8 adds a vertical edge, 9 removes shake.
For scene 9 the mm labels only change geometry supplied to alignment.
The 640 rows per method reuse trajectories and are not independent field
samples. The changed strips in 4 and 8 are synthetic post-noise additions
without physically integrated object blur or updated shot noise.
The brightness plane and sharpness tests cover selected rows, not whole tiles
or tile seams. The benchmark samples 12 rows from a 2x 160 by 128 centre
crop. Colour and missing-wave cases have no fine-wave pass verdict.

Summary values are median paired percentage reductions in RGB texture RMSE
and luma strip RMSE. Positive means better. Wins count lower texture error.
The strip is flat except for scenes 4 and 8. A detail pass requires at least
15% of the sensor-integrated wave amplitude, at least twice its horizontal
alias and phase error within 20 degrees. The same criterion was used before
this experiment. Amplitudes and aliases are medians in linear units.

Combined wins texture in 248/256 normal cases. Median error falls 19.77%
and flat error falls 48.25%. The latter comes from additional spatial
pooling on smooth tiles. Detail passes rise from 162 to 181. At 460 mm
and 1/4 s the count remains zero out of 32. Median missing-wave leakage
rises from 0.000199 to 0.000325. Telephoto median alias rises from
0.002155 to 0.002370 even as aggregate alias falls. Do not enable by default.
The next test should use independent natural RAW bursts, full overlapping
tiles, calibrated CFA colour, per-pixel motion protection and a check that
reprojected detail predicts independent frames. No device memory, power,
performance, DNG or actual lens claims follow from these host results.

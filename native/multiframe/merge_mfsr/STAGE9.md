# Stage 9 • Preserving small text

Open Text.html locally. Choose font and scene, ISO and output size.
The viewer samples 230 mm only, and uses identical display processing.
The first row is the C++ Adaptive Freeze merge. The second adds selective
refinement in Python. The last shows the target sampled at output size.
The solver never sees that target, a font, transcription or OCR prediction.
The separate Stage 8 spectral branch is excluded in this experiment.

Use the cumulative patch only on tree bedd1dff04fa8fd827eef9d2ac2009f212c92e0e.
Run bash run_text.sh under native/multiframe/merge_mfsr. Requires g++ C++20,
uv with NumPy, SciPy, Pillow and Linux DejaVu Sans and Serif fonts.
No application changes. Each synthetic burst has 12 RGGB frames with
subpixel translation, approximate Gaussian blur, Poisson and read noise
and clipping. 35 and 230 mm label two motion profiles. These are small
96 by 64 simulations without a physical shutter or calibrated lens model.
Scoring covers the central 80 by 16 input region at 1.5x and 2x. Scales
reuse the same bursts. The 160 bursts yield 320 output cases, including
64 blank controls. First 80 bursts are development (all.csv), remaining
80 use new serif strings and random draws (hold.csv).

Plain fits per-channel RAW residuals three times using the overlap of
output pixels with sensor footprints. Guard checks agreement between
alternate frames and damps updates with predicted noise. Selective also
checks local brightness and colour variation separately. It limits
common-channel steps to available headroom. It cannot restore intensities
above the white level and is not HDR. The simulator clips display targets
at white. Base uses unclamped linear predictions for numerical scores.
All three trial branches bound output to [0,1]. Edge and shadow results
still need device validation. The correction is not a generative model.

Report columns give group, method, output cases, median paired RGB and
chroma RMSE reductions (%), RGB wins, false and missed stroke pixels,
blank deviations and out-of-range channel samples. Chroma uses differences
from green. Kinds 0 through 4 are print, colour, shadow, bright and blank.
Ink coverage is projected along the known paper-to-ink RGB direction in
the scorer alone. False means target below 25% and estimate at least 50%.
Missed means target above 75% and estimate below 50%. Blank checks absolute
mean channel change above 0.05. These are pixel counts, not OCR accuracy,
topological guarantees or measured optical resolution. Compare within
each scale. Dynamic-range extension, real text, natural textures, moving
subjects and native integration remain open. Use the base path by default.

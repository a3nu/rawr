# Stage 25: the mosaic printed on colours, blurred frames, and purple base DNGs

1 January 2027, after the owner's photographs with the Stage 24 build on the Oppo Find X9 Ultra. Causes were found in
code and simulation; **nothing here has run on a phone yet**.

## What the photographs showed, and why

| Seen | Cause | Change |
| --- | --- | --- |
| Base DNGs purple | The running job never learned that its frames were quad; only the saved journal did. Quad samples were written as Bayer | `MfsrCaptureService::start` copies the burst's mark; the base checks the samples themselves before converting |
| Dots over a yellow "40" (2x) | The kernel took one average colour for all samples around a position. At a coloured edge the wrong share ended up as brightness, in the rhythm of the mosaic. A steady hand samples the same places in every frame, so nothing averaged it out | A colour map of the whole burst, `Tint` |
| Patterns in flat areas (20x) | The same, and noise shaped by the grid | `Tint`; areas within the noise are averaged more (`flatMix` .35 to .6) |
| Motion blur on 6x though held still | Up to 30 frames from before the press were used, and the reference was the *middle* one. Blurred frames only counted a little less | See below |
| 6x softer than the build before | The same two causes | |

Stage 24's benchmark missed the pattern: its simulated hand always moved a lot. `tools/frame_sr/resolution/capture.cpp`
now takes the size of the hand movement and a number of blurred frames.

## The colour map

`Tint.cpp`, on the CPU, once per burst. Aligned frames are laid on the reference's grid, then brightness and colour are
solved for together; both may bend, colour three times less readily. It is the same for Bayer, quad and quad the
camera converted. Two guards follow: colour within the noise is smoothed, and so is colour that changes little against
the brightness around it, because fine grey detail looks slightly coloured to any mosaic. Without the second guard
grey detail got worse (adapter test: 5.1 codes against 2.5 in Stage 24; with it 1.6).

The kernel subtracts the map from every sample, fits brightness, and adds the map back. Merging still uses the original
samples. Converting every frame to full colour first was tried and is worse: 2.12 against 1.27% error.

The GPU takes the map as a variant (`kFreezeTint`) and matches the CPU as before. At 12.6 MP with four host threads the
map takes 3.0 s for 12 frames and 4.6 s for 30. Without memory for it the photo is made the old way.

Brightness error in percent of white, 2x, 12 quad frames, Stage 24 to now:

| Scene | Steady hand | Normal movement |
| --- | --- | --- |
| Coloured print, soft lens, noisy | 2.94 to 1.48 | 1.58 to 1.13 |
| Coloured print, sharp lens | 4.22 to 2.52 | 2.19 to 1.42 |
| Text, sharp lens | 4.15 to 3.45 | 2.55 to 2.40 |
| Asphalt, sharp lens | 2.21 to 1.97 | 1.35 to 1.35 |

A steady phone still gives a less detailed photo than a slightly moving one: fine detail (0.5 to 0.8 cycles per
photosite) correlates .67 to .70 against .88 to .89, unchanged by this stage. Flat areas are about 30% less noisy; the weak rhythm of
the grid in that noise has the same share as before. Very small dark blue print loses some of its blue.

## Blurred frames

- Sharpness is measured on the finest green differences, less the noise expected there. Stage 24's measure, from samples
  further apart, gave frames smeared over three photosites full marks.
- Frames below 0.7 of the sharpest are left out while a third, at least four, remain. Strict uses 0.8 and keeps eight.
  The photo's description says how many.
- For frames from before the press the newest is the reference, as the photo should show the moment of the press. A
  clearly sharper one (5%) within a quarter of a second replaces it. The base DNG is the same frame.
- If the gyroscope saw most of the buffered frames move far more than the newest ones, the app takes new frames after
  the press and shows "Hold still" (`settledJustNow`). It compares the phone with its own calm, not with a fixed limit.

With eight of twelve frames blurred the error falls from 4.87 to 2.52 (sharp lens) and 2.61 to 1.54 (soft lens).

## Checks

`run_freeze.sh` with the colour map for both mosaics; `tint_test.cpp` (pattern on coloured edges, threads, cancelling,
which frames are blurred); the adapter and gyroscope tests. No automatic test covers the purple base DNG: the job that
writes it does not build on a host.

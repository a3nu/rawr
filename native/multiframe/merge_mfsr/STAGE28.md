# Stage 28: colour fringes, specks in foliage, and a cheaper reconstruction

Answers the owner's test of build 8 (2 January 2027): coloured artifacts along blown edges, specks in foliage, and a
hot phone (eight photos: nearly 10% of the battery and 15 minutes). Everything here is simulated or measured on a desktop
processor. **It has not run on a phone.**

## Where the colour came from

Two causes, both also amplified by 2×:

1. **The lens.** Red, green and blue do not land in the same place (lateral chromatic aberration). It is in the base DNG
   too, but it is neither the quad pattern nor the demosaic. `findFringe` (`Fringe.h`) measures a shift and a magnification for red and for
   blue from the aligned burst: windows over the whole picture, red and blue samples against green, clipped places left
   out, and a robust fit. Two halves of the windows must agree, otherwise nothing is corrected. Each sample is then used where
   it belongs. The base DNG is not corrected. RawLens also measures lateral colour from the photo; the code here is our own.
2. **Good frames turned away.** At a sharp edge or a small glint, a frame half a photosite off gives a different average in
   one colour, and counted as movement. The judgement now allows for what an edge there can explain. Real movement is still rejected.

## The drawing

`Draw.h` replaces the Freeze kernel in the app. (`Freeze.*` and `reconstructRow` remain for the tests and benchmarks.)

- Slope, noise and kernel size are worked out once per 2x2 photosites with the colour map (`Tint::Node`), not for every
  output pixel and frame. The colour is taken off the samples beforehand (`fillBand`).
- The GPU reads frames as textures, one band of 256 rows at a time. Estimated reads per pixel and frame: about 10, from 60
  to 100. **Not measured on a phone.**
- The processor draws the same picture (`drawRow`); `run_draw.sh` compares them: RMS 3e-4, peak 0.022 at hard edges, from
  the GPU's coarser texture filter steps. It now takes up to 16, 12 or 8 frames at 1×, 1.5× or 2×.
- Alignment works on several values at once. Simulated 12.5 MP quad burst, 6 frames, 4 desktop threads: 20.6 to 2.5 s
  with moving leaves, 6.0 to 1.6 s without, same frames and areas kept.

## Results

Error in percent of white, brightness / colour, 2×, 12 frames, build 8 to now. `CA` is the lens's colour shift in
photosites. The correction was given the true shift here, as these pictures are too small to measure it.

| Scene | Build 8 | Now |
| --- | --- | --- |
| Glints on foliage | 1.42 / 2.80 | 1.27 / 2.20 |
| Glints on foliage, CA 0.5 | 3.58 / 4.70 | 1.70 / 2.73 |
| Glints on foliage, CA 1 | 6.03 / 8.22 | 2.28 / 2.72 |
| Glints, wind, CA 0.5 | 3.82 / 4.76 | 2.51 / 2.78 |
| Small text | 1.60 / 2.32 | 1.47 / 1.86 |
| Small text, CA 0.5 | 3.77 / 4.24 | 2.10 / 2.12 |
| Blown window edge | 0.80 / 1.36 | 0.78 / 1.36 |
| Blown window edge, CA 0.5 | 1.16 / 2.04 | 1.01 / 1.55 |
| Blown window edge, CA 1 | 1.68 / 3.90 | 0.97 / 1.37 |
| Packaging | 0.68 / 1.66 | 0.60 / 1.37 |
| Foliage without glints | 0.60 / 1.75 | 0.57 / 1.67 |

Visibly wrong colour (over 15% of the range) on glints with CA 0.5: 12.4% of the picture before, 3.8% now.

How well the shift is measured (`fringe_test`, 768x768): Bayer 0.66/0.36 and quad 0.66/0.37 for a true 0.67/0.35 in red;
in blue on quad 0.60/0.33 for the same size. Colour error 0.033 to 0.019 and 0.032 to 0.020. In an earlier set of harder scenes one
with heavy noise and only straight edges gave a false 0.29 in red.

## Found on the way

- A frame that did not reach a place, past its own border, counted as agreeing there. The kernel was then too small for the
  samples that exist and drew teeth along edges. Only in this stage's code, never in a build. `tint_test` covers it.
- A scene of nothing but perfectly vertical lines has no vertical position. The aligner then picks any, and the
  strips that the frames miss come from the reference alone. One mark anywhere in the picture is enough.

## Against the other projects

Read, not copied. No photo has been run through all of them, so nothing here says whose picture is better.

| | Rexolution | RawLens MFSR v2 | RawLens LK-R v2 | Ours |
| --- | --- | --- | --- | --- |
| Approach | Refines a finished Rexture merge against every frame, to about 24 MP | Kernel merge, mostly on the GPU | Starts from a learned demosaic, then solves against every frame | Kernel merge with a joint colour map |
| Neural network | no | small ones | one, for the start | no |
| 2×, full view | no figure found | 4.75 s (S26) and 5.3 s (S25 Ultra), 16 frames; 17 to 18 s on a Mali-G615 | 17 s on an Apple M1, 16 frames; no phone figure found | 27 to 61 s on the owner's phone, 11 and 12 frames, build 8 |

RawLens MFSR v2 is far ahead on speed, on other phones than the owner's: its alignment and merge run on the GPU. The textures in `DrawGpu.cpp` follow that
lesson. The next step is alignment and the colour map on the GPU.

## Open

- Time, heat and the fringe measurement on real photos.
- Remaining specks on glints, more with a shift; fine text keeps some false colour.
- Alignment and the colour map still use the processor.
- The Vivo X300 Ultra at 170 and 340 mm gives soft photos. Deferred by the owner.

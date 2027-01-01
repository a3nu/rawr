# Stage 24: quad data, the merge's own blur, and a resolution benchmark

1 January 2027, after the owner's photographs: jagged lines on 6x. Simulated unless it says otherwise; **nothing here has
run on a phone yet**.

## What changed

- **Quad sensors.** The kernel, aligner and GPU shader take the samples of a 2x2 quad sensor as they are (`Bayer`
  values 4 to 7, `kFreezeQuad`). Same-colour samples lie further apart there, so the kernel reaches further (`reachOf`).
  The output mosaic is always ordinary Bayer. Half-float taps (`kFreezeMixedTap`) are refused for quad: one sample choice
  flipped with four frames.
- **Which mosaic?** `MosaicLayout.h` decides from the reference frame's samples: neighbours differ most where the
  colour filter changes. So a camera that already converted its quad pixels is merged as Bayer, whatever the lens
  profile says. A dark or colourless frame is unclear; then the lens profile counts.
- **The app keeps the quad samples.** While MFSR is active, the frame ring copies the camera's own rows before the
  viewfinder's remosaic (RAW16, 2x2 blocks). Packed RAW10 and larger blocks still go through the remosaic. Each frame
  is marked, and a burst never mixes the two. Calibration always measures Bayer frames.
- **Deblur.** Averaging samples around an output position costs contrast. `Deblur` is the regularised inverse of that
  measured blur, on brightness only. Lens blur stays. It does nothing where the detail is no stronger than the noise
  expected there, with two frames or fewer, or in blown highlights.

## Does it resolve more than enlarging?

**Correction (Stage 25):** the simulated hand below always moves well. A very steady phone gets less detail, and with
this stage a dot pattern on coloured edges.

`tools/frame_sr/resolution/bench.py`: a scene four times finer than the sensor, moved by hand-like shifts, sampled
with noise, registered by the real aligner and merged by the real CPU kernel. *Error* is the RMS difference from the
scene in percent of white. *Fine* is the correlation with the scene between 0.5 and 0.8 cycles per photosite, detail a
12 MP photo cannot hold (1 is perfect). "Flawless 12 MP" has all three colours everywhere and no noise, which no
camera delivers; it is enlarged with Lanczos.

Sharp lens, 2x, error / fine:

| Scene | ISO, frames | One frame, enlarged | Flawless 12 MP, enlarged | MFSR, Bayer | MFSR, quad | MFSR, quad remosaiced first (before) |
| --- | --- | --- | --- | --- | --- | --- |
| Text | 100, 12 | 4.22 / .47 | 3.53 / .58 | 2.14 / .92 | 2.33 / .91 | 5.10 / .55 |
| Text | 800, 12 | 4.76 / .42 | 3.53 / .58 | 2.42 / .87 | 2.55 / .88 | 5.01 / .57 |
| Text | 3200, 24 | 6.36 / .32 | 3.53 / .58 | 2.76 / .83 | 2.72 / .85 | 4.81 / .61 |
| Asphalt | 100, 12 | 2.55 / .46 | 2.11 / .62 | 1.14 / .93 | 1.16 / .93 | 3.50 / .46 |
| Asphalt | 800, 12 | 2.86 / .41 | 2.11 / .62 | 1.34 / .89 | 1.35 / .89 | 3.51 / .46 |
| Asphalt | 3200, 24 | 3.86 / .31 | 2.11 / .62 | 1.57 / .84 | 1.55 / .85 | 3.29 / .54 |
| Cloth with a label | 100, 12 | 3.24 / .45 | 2.76 / .56 | 1.95 / .91 | 1.91 / .90 | 3.17 / .64 |
| Cloth with a label | 800, 12 | 3.63 / .39 | 2.76 / .56 | 2.07 / .87 | 2.06 / .87 | 3.23 / .64 |
| Cloth with a label | 3200, 24 | 4.79 / .29 | 2.76 / .56 | 2.18 / .85 | 2.16 / .84 | 3.15 / .68 |

Limits, from the same runs:

- **A soft lens leaves nothing to recover.** With 0.8 photosites of lens blur the 2x photo resolves no more than the same
  stack at 1x, and a flawless 12 MP photo is as good or better. It still beats one frame: asphalt at ISO 800, error 0.65
  against 1.44.
- **Nothing but a repeating pattern in view fails.** On bare cloth filling the frame the aligner locks onto the wrong
  thread: error 3.71 against 2.84 for one frame enlarged. Anything else in view (a label, a fold) fixes it.
- **Faint false colour stays on fine text**: 3.0 (Bayer) and 3.6 (quad) against 4.1 for one frame and 1.0 for a flawless
  12 MP photo. Borders between two colours of equal brightness are softer than the scene's.

## Noise

Flat areas, brightness noise in percent of white, one quad frame against the finished 2x photo:

| ISO, frames | One frame | MFSR 2x |
| --- | --- | --- |
| 100, 12 | 0.52 | about 0.10 |
| 800, 12 | 1.51 | about 0.29 |
| 3200, 24 | 3.27 | about 0.44 |

Measured before the last adjustment of the deblur, which only made it more careful with noise.

## Checks

GPU against CPU reference for every variant, quad included (`run_freeze.sh`); `deblur_test.cpp`; the adapter test
recognises and rebuilds both mosaics. Through the app's own merge step, a quad burst not marked as quad was recognised
and its colours matched the Bayer burst within 0.02%.

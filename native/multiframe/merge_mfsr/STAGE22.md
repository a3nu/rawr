# Stage 22: MFSR stands on its own

The owner's sign-off changed Stage 21's design: no hand-over to Rexture, own settings, selected lenses only, linear
DNG. The behaviour is described in [docs/mfsr.md](../../../docs/mfsr.md); this is the evidence.

**Superseded in part:** here 1.5× and 2× still enlarged the centre of the frame; see [Stage 23](STAGE23.md).

## Weak bursts (synthetic, PSNR in dB against the truth)

`plain` is ordinary enlargement of one frame. One frame is reconstructed as a pair of copies with a doubled noise
model; two or three are padded with ignored frames.

| Scene | Scale | plain | 1 | 2 | 3 | 4 | 8 | 12 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| ISO 100 | 1× | 33.2 | 37.5 | 39.5 | 41.4 | 43.3 | 42.9 | 42.9 |
| ISO 100 | 1.5× | 33.4 | 36.0 | 38.7 | 39.9 | 41.4 | 42.2 | 42.2 |
| ISO 100 | 2× | 33.4 | 36.0 | 38.7 | 39.9 | 41.4 | 42.2 | 42.2 |
| ISO 1600 | 1× | 32.4 | 36.0 | 37.9 | 39.5 | 40.6 | 41.4 | 41.9 |
| ISO 1600 | 1.5× | 32.7 | 34.9 | 37.5 | 38.7 | 39.8 | 40.9 | 41.3 |
| ISO 1600 | 2× | 32.7 | 34.9 | 37.5 | 38.7 | 39.7 | 40.9 | 41.3 |

A motionless burst of 4 or 12 frames was never worse than one frame.

## Found on the way

The GPU kernel refused outputs above 12,500,000 pixels, so a 4096 × 3072 readout (12,582,912) could not be
reconstructed at all. The limit is now the agreed 12.6 MP.

## Checked

- A saved 12-frame test burst through the app's native path on a Linux host with software GLES: 1.5× full, 2× with
  little memory, one frame, three frames on the processor, and the last resort. Each DNG round-trips losslessly;
  LibRaw opened those of the 1.5× runs and the last resort as expected, with matching brightness and framing.
- Host tests `frame_sr_adapter`, `frame_sr_geometry`, `frame_sr_capture`, `capture_job`, `dng_capture`,
  `camera_profile` (built without `-Werror`, which this GCC trips over), and the app's unit tests.

## Not checked

No photograph on a phone. The post-press collection, the gyroscope and the viewfinder overlay have only unit tests or
a compiler behind them.

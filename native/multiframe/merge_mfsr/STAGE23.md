# Stage 23: the whole view at every scale

The owner corrected the meaning of the scale. Stages 20 to 22 followed the handoff notes: 1.5× and 2× enlarged the
centre of the frame to about 12.5 MP. They now enlarge the whole view: 12.5 MP becomes about 28 or 50 MP, and 1× stays
at 12.5 MP. MFSR crops nothing, and the viewfinder box is gone.

## What changed

- The kernel takes outputs up to 64 MP and hands over finished tiles. Before, it kept the whole output as floating
  point, which would take 800 MB at 50 MP. Its arithmetic is unchanged.
- The processor takes at most 8, 5 or 4 frames at 1×, 1.5× or 2×, as its time grows with the output.
- If both engines fail, the base frame is saved at its normal size.

## Checked

The saved 12-frame synthetic burst (4080 × 3060, 8 frames usable) through the app's native path, on a Linux host with
software GLES:

| Scale | Output | Lossless DNG | Peak memory of the test process |
| --- | --- | ---: | ---: |
| 1× | 4080 × 3060 | 58 MB | 1231 MiB |
| 1.5× | 6120 × 4590 | 125 MB | 1320 MiB |
| 2× | 8160 × 6120 | 214 MB | 1445 MiB |

About 310 MiB of the peak is the burst itself, which the app reads from storage one frame at a time. Every DNG
round-trips losslessly and opens in LibRaw. Shrunk to sensor size, the 1.5× and 2× outputs match the 1× output: same
mean, mean absolute difference 0.0039 and 0.0003 of white (0.13 against the old centre crop).

## Not checked

No photograph on a phone, and no time at these sizes. The Stage 20 phone runs reconstructed 12.5 MP from 12 frames in
2.2 s (Oppo) and 3.1 to 3.6 s (Vivo); at the same speed per output pixel that is 5 to 8 s for 28 MP and 9 to 14 s for
50 MP, plus alignment, which now covers the whole frame, and saving.

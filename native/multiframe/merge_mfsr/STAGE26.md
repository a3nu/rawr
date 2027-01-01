# Stage 26: jagged coloured edges, the frozen viewfinder, and speed

1 January 2027. Answers the owner's fourth phone test (Stage 25 build). **Nothing here has run on a phone.**

## What the phone showed

The door at 50 MP had a rhythm along its upright edges of exactly eight output pixels, the quad mosaic's period at 2x.
The 12 MP base DNG had none, so the merge made it. The Stage 25 colour map let red and blue bend away from green equally
everywhere. Across a sharp coloured edge its guess was wrong by the same amount all along the edge; subtracted
from samples of different colours, that becomes light and dark steps.

With a perfect colour map the same kernel draws these scenes cleanly, so only the map changed.

## The colour map now

- Green, red and blue are solved for together. Around an edge they change in a fixed proportion. That proportion (a
  three by three covariance) is measured around each place from the solution so far, twice, and used to solve again.
- Cells of eight by eight photosites stop when they no longer change; coloured edges get up to ten sweeps per round.
- Four rows are solved side by side, each two photosites behind the one above. Same result, less waiting.
- False colour on fine grey detail is still removed, but not where colour varies along with brightness, as at an edge.

Tried and dropped: following the edge's direction, limiting values to the neighbours' range, one line per window fitted
between each colour and brightness. Each was worse on some scenes.

Error in percent of white, brightness / colour, 2x, 12 quad frames, Stage 25 to now. Scenes: `tools/frame_sr/resolution/scenes.py`.

| Scene | Steady hand (0.1 photosites) | Normal movement (1) |
| --- | --- | --- |
| Door | 1.14 / 2.15 to 0.89 / 1.19 | 0.67 / 1.85 to 0.57 / 1.13 |
| Packaging, pink cone | 1.27 / 2.55 to 1.02 / 1.88 | 0.62 / 1.97 to 0.55 / 1.55 |
| Foliage | 1.53 / 3.70 to 1.07 / 2.15 | 0.57 / 2.41 to 0.50 / 1.93 |
| Hair | 1.00 / 2.00 to 0.82 / 1.41 | 0.61 / 1.32 to 0.58 / 1.14 |
| Coloured print, sharp lens | 2.52 / 4.70 to 2.17 / 3.11 | 1.42 / 3.67 to 1.25 / 2.63 |
| Text, sharp lens (brightness) | 3.45 to 3.32 | 2.40 to 2.38 |
| Asphalt, sharp lens (brightness) | 1.97 to 1.92 | 1.35 to 1.34 |

Jaggedness of a straight edge (brightness varying along it, mean of four colour pairs): 0.71 to 0.44 steady, 0.42 to
0.20 with half a photosite of movement. Ordinary Bayer improves alike. Still visible with a phone held perfectly
still: dots on a thin dark line against a strong colour, and small print on a strong colour.

## Noise

Brightness error in percent of white, quad, 2x. The noise column is the noise of one sample in the door scene.

| Noise of one sample | 4 frames | 12 frames | 30 frames |
| --- | --- | --- | --- |
| Door, 1.6% | 1.37 | 0.82 | 0.63 |
| Door, 3.3% | 1.87 | 1.52 | 1.04 |
| Door, 7.5% | 3.35 | 2.43 | 1.69 |
| Foliage at the last level | 3.10 | 2.06 | 1.51 |
| Hair at the last level | 2.59 | 2.03 | 1.62 |

These were measured just before the grey detail guard was refined. The simulation has no long exposure blur.

## Viewfinder

A lens change waited for a running MFSR merge, because it ran on the camera's own buffers ("live"). MFSR never needed
them: it reads the saved burst. It now always runs from that, as Rexture does with hot pixel correction on, so a lens
change goes ahead and the buffers are free once the burst is saved (`MfsrCaptureService.cpp`, `live`). A change while
the burst is still being written waits for that. A raw dump with MFSR on an ordinary Bayer lens now gets its frames too.

## Speed

- What the kernel gathers around every output pixel only feeds broad averages. With the colour map two by two output
  pixels now share it: 80 reads per frame and pixel instead of 292 for quad, 52 instead of 160 for Bayer. The score of every
  scene stayed the same to 0.01. Software GPU, 12 frames, 2x: 8.6 to 4.1 s quad, 5.7 to 2.5 s Bayer; buffers 7.5 to 2.8 MB.
- The colour map at 12.6 MP, 12 frames, four host threads: 2.7 s (door) to 3.4 s (foliage everywhere), 2.9 s before.
- The photo's description now gives the colour map's time by itself ("colours").

## Checks

`run_freeze.sh` (GPU against CPU, both mosaics), `tint_test.cpp` with a straight coloured edge that fails with the Stage 25 map.
The viewfinder change has no automatic test: the capture service does not build on a host.

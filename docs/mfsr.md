# Multiframe super resolution (experimental)

The durable record of the MFSR work: goal, constraints, where the code is and what comes next. Stage reports with
the detail are in [native/multiframe/merge_mfsr](../native/multiframe/merge_mfsr/).

**In the app as a merge of its own** (Multiframe → Merge Algorithm → MFSR,
[Stage 22](../native/multiframe/merge_mfsr/STAGE22.md), [Stage 23](../native/multiframe/merge_mfsr/STAGE23.md)). First real photographs: 1 January 2027, see
[Next](#next).

## Goal and constraints (from the owner)

- Real photographic detail and lower noise, first for static handheld scenes and text. No learned models and no
  generated detail. Prefer rejecting a frame to inventing detail.
- Keep the base DNG, colour, geometry, crop, calibration and the existing HDR+ Quality and Rexture paths unchanged.
- **The photo always shows the lens's whole view.** From 12 or 12.5 MP frames, 1× gives the same megapixels with more
  detail and less noise; 1.5× and 2× multiply the width and height, so 12.5 MP becomes about 28 or 50 MP. MFSR never
  crops or zooms. (The first versions, following the handoff notes, enlarged the centre to 12.5 MP. The owner
  corrected that on 1 January 2027.)
- Ordinary Bayer, 8 to 16 MP input.
- Only on in-sensor zoom lenses, and on lenses with no 48/50 MP output in the app.
- With MFSR selected on such a lens it never hands over to Rexture: it adapts and always gives a usable photo.
- Below about 6 GB total working memory including camera and GPU. No root.
- Targets: Vivo X300 Ultra and Oppo Find X9 Ultra, 14 to 460 mm equivalent, ISO 50 to 12800. Handheld trials may
  use 1/4 s on wide lenses, sparingly at 35 mm, and prefer 1/8 s or faster on tele. Count a crop once. Do not
  hard-code an OIS policy.
- Menu: Multiframe → Merge Algorithm → MFSR, default 1.5×, frame count automatic by default (12 when chosen by hand).
  The merged DNG is linear, three colours per pixel; its size is not a concern. Freeze uses the reference frame for
  moving areas; Blur and Remove are research modes.

## In the app

**Settings** (shown while MFSR is the merge; `settings/model/Mfsr.kt`)

| Setting | Default | What it does |
| --- | --- | --- |
| Scale | 1.5× | Output width and height over the sensor's: 1×, 1.5× or 2× |
| Auto frame count | on | Up to 30, from noise, hand movement and free memory; off shows a slider (4 to 30, default 12) |
| Strict frame selection | off | Collects after the press; leaves out soft, drifted and differently exposed frames |
| Alignment aid | off | Collects after the press and shows the drift in the viewfinder |

- **Framing.** The scale does not change it. Framelines and composition crops work as with the other merges, on the
  larger photo.
- **Lenses.** `image.superResolution` in the lens profile decides; the lens editor has a switch. A saved copy of a
  built-in lens without the flag follows the built-in one. Any other lens qualifies as a 12 MP lens whose camera has
  no larger output. On other lenses Rexture merges, and the viewfinder says so before the shot.
- **It adapts, always with the whole view.** Every step is noted in the photo's description.

  | Situation | Result |
  | --- | --- |
  | Enough frames and movement | Full reconstruction |
  | Four or more frames, too little movement | Same size, less noise, less added detail |
  | One to three usable frames | Same size, little or no added detail |
  | Little memory | Fewer frames, nearest the base; after a failed attempt four, then one |
  | GPU fails | Processor, much slower, with at most 8, 5 or 4 frames at 1×, 1.5× or 2× |
  | Both fail | The base frame at its normal size |

  If the camera delivers fewer than two frames at all, the app takes its ordinary single photo. If the saved burst cannot be read, the photo fails with `mfsr_failed`.
- **A crash does not loop.** `<job>.mfsr` beside the saved burst names the running engine; a recovered capture starts
  with the next one down.
- **Collecting after the press** (`MfsrCollection.kt`). The gyroscope gives each frame's blur and drift. Strict takes
  at most twice the target (28 at most), waits about 5 s for 12 frames of 1/8 s, and drops frames past 1.6 times the
  typical blur or 12% of the short side. The gyroscope sees turning, not sideways movement, and repeated frames are
  not detected. In-sensor zoom modes may report the lens's full focal length; the drift is then underestimated.
  Flash and long exposures keep their own collection.
- **Files.** The merged DNG is LinearRaw with one gain map over three planes and a noise profile measured from the
  output. LibRaw reads it. The app's own DNG viewer and converter only read mosaics and refuse it. The JPEG is
  developed from a mosaic sampled from the reconstruction, through the normal demosaic, so the DNG holds slightly
  more colour detail.
- **Memory.** One RAW frame is read at a time: 6 bytes per frame and sensor pixel, 6 bytes per output pixel
  (300 MB at 50 MP) and 256 MiB, within half of the available memory and at most 2.5 GiB.
  The GPU delivers finished tiles straight into the photo; a second copy would take 800 MB at 50 MP.
- **White balance.** The frames are balanced with the base frame's neutral point before merging and unbalanced after,
  so the DNG still holds sensor colours. The kernel shares fine detail between the colours; without this every edge
  was tinted green (phone, 1 January 2027; simulated false colour 4.8% without, 0.4% with, on Bayer data).
- **Exposure.** Frames within 5% of the base frame's exposure are scaled to it; others are left out.
- **No focus or exposure lock in ordinary shots,** the same as Rexture: the frames were buffered before the press.
  Collecting after the press holds the app's auto exposure, but not the camera's own, and does not lock focus.
- Captures journaled by the first MFSR build carry no scale and are finished at 1×.

## Code

| Part | Path |
| --- | --- |
| CPU reference and alignment | `native/multiframe/merge_mfsr/{Reference,Alignment,Coverage}.cpp` |
| GLES 3.1 kernel and variants | `native/multiframe/merge_mfsr/Freeze.{h,cpp,glsl.inc}` |
| RAW16 adapter, app step and output metadata | `app/src/main/cpp/capture/multiframe/frame_sr/` |
| Call site | `app/src/main/cpp/capture/multiframe/mfsr/MfsrCaptureJob.cpp` (`runMfsr`) |
| Settings, lens rule, automatic frame count | `settings/model/Mfsr.kt` |
| Settings sent at the press | `integration/MultiframeWire.kt` → `capture/multiframe/MultiframeWire.h` |
| Collection after the press, gyroscope | `integration/MfsrCollection.kt`, `integration/HandMotion.kt` |
| Viewfinder | `ui/viewfinder/MfsrViewfinderOverlay.kt` |
| Host replay and benchmark | `tools/frame_sr/` |
| Phone benchmark APK | [gpu-tests/freeze](../gpu-tests/freeze/README.md) |

`capture/multiframe/mfsr/` is the app's existing Rexture and HDR+ merge job; MFSR is one step inside it.

```sh
bash native/multiframe/merge_mfsr/run_freeze.sh   # shader variants against the CPU reference (Linux, Mesa)
bash tools/frame_sr/build.sh                      # CPU journal replay
bash tools/frame_sr/build_gles.sh                 # then tmp/s17/replay_gles; FRAME_SR_GLES_VARIANT picks a variant
```

## What the research established

All synthetic. None of it shows optical resolution gain or handheld success on a phone.

- A request for 2× needs effective frame count 7.5 and phase coverage 0.32; 1.5× needs 3.5 and 0.13, with at least
  four usable frames. Below that the result is labelled as limited.
- At a fixed shutter in simulation, 30 frames against 12 cut median flat noise 38.5% and texture error 1.4%. 32
  added almost nothing over 30. Fine-detail passes did not change with count. Keep 12 as the short default and offer
  24 or 30 for static low light. At 1/8 s, 30 exposures alone take 3.75 s.
- Host CPU reconstruction of the 12-frame 2× fixture takes over a minute on a busy machine; GLES matches it within
  one 12-bit code.
- Spectral and regional refinements (Stages 10 to 15) are research and are not in the GLES path.

## Next

1. More photographs on the two target phones (the first, at 2x, showed the green edges and jagged lines): size, orientation, colour, corners, distortion
   correction, processing time, the notes in the description, and the drift dot's direction.
2. Quad data, **the next thing to do**: the Oppo in-sensor zoom lenses give quad frames that are remosaiced before MFSR
   sees them, which breaks thin slanted lines into beads (the owner's jagged 6x; the softer 20x hides it). In a
   simulation at 2x with a sharp lens the detail error was 3.4% remosaiced against 1.8% with the original samples and
   1.6% for real Bayer; the kernel still needs wider colour support for quad. Detail remosaic did not help. Keep the
   original samples in capture and reconstruction, and compare on the phone.
3. Taking another photo while MFSR processes: it holds the burst's ring frames for longer than Rexture does.
4. Real-scene comparisons with Rexture: text, motion, highlights and seams. Then tune the automatic frame count,
   whose noise target and movement floors are estimates.
5. Cancel MFSR when the capture service shuts down (the aligner and kernel accept a flag; nothing sets it yet).
6. Move to Vulkan only if GLES proves too slow or unstable inside the app.

The version goal mentioned for this is 0.4.0. Bump it when the phone photographs confirm MFSR is usable, not before.

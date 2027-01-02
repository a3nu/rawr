# Multiframe super resolution (experimental)

The durable record of the MFSR work: goal, constraints, where the code is and what comes next. Stage reports with
the detail are in [native/multiframe/merge_mfsr](../native/multiframe/merge_mfsr/).

**In the app as a merge of its own** (Multiframe → Merge Algorithm → MFSR,
[Stage 22](../native/multiframe/merge_mfsr/STAGE22.md), [Stage 23](../native/multiframe/merge_mfsr/STAGE23.md),
[Stage 24](../native/multiframe/merge_mfsr/STAGE24.md),
[Stage 25](../native/multiframe/merge_mfsr/STAGE25.md),
[Stage 26](../native/multiframe/merge_mfsr/STAGE26.md),
[Stage 27](../native/multiframe/merge_mfsr/STAGE27.md),
[Stage 28](../native/multiframe/merge_mfsr/STAGE28.md)). First real photographs: 1 January 2027, see
[Next](#next).

## Goal and constraints (from the owner)

- Real photographic detail and lower noise, first for static handheld scenes and text. No learned models and no
  generated detail. Prefer rejecting a frame to inventing detail.
- Keep the base DNG, colour, geometry, crop, calibration and the existing HDR+ Quality and Rexture paths unchanged.
- **The photo always shows the lens's whole view.** From 12 or 12.5 MP frames, 1× gives the same megapixels with more
  detail and less noise; 1.5× and 2× multiply the width and height, so 12.5 MP becomes about 28 or 50 MP. MFSR never
  crops or zooms. (The first versions, following the handoff notes, enlarged the centre to 12.5 MP. The owner
  corrected that on 1 January 2027.)
- 8 to 16 MP input: ordinary Bayer, 2x2 quad, or quad that the camera already turned into Bayer.
- Only on in-sensor zoom lenses, and on lenses with no 48/50 MP output in the app.
- With MFSR selected on such a lens it never hands over to Rexture: it adapts and always gives a usable photo.
- Below about 6 GB total working memory including camera and GPU. No root.
- Targets: Vivo X300 Ultra and Oppo Find X9 Ultra, 14 to 460 mm equivalent, ISO 50 to 12800. Handheld trials may
  use 1/4 s on wide lenses, sparingly at 35 mm, and prefer 1/8 s or faster on tele. Count a crop once. Do not
  hard-code an OIS policy.
- Menu: Multiframe → Merge Algorithm → MFSR, default 1.5×, frame count always automatic (the owner dropped the
  manual choice: it only allowed worse photos).
  The merged DNG is linear, three colours per pixel; its size is not a concern. Three motion modes: Freeze, Blur
  and Remove, each decided place by place (the owner confirmed all three as required on 2 January 2027).

## In the app

**Settings** (shown while MFSR is the merge; `settings/model/Mfsr.kt`)

| Setting | Default | What it does |
| --- | --- | --- |
| Scale | 1.5× | Output width and height over the sensor's: 1×, 1.5× or 2× |
| Motion | Freeze | What becomes of moving things: Freeze keeps them sharp, Blur gives trails, Remove takes them out |
| Strict frame selection | off | Collects after the press; leaves out soft, drifted and differently exposed frames |
| Alignment aid | off | Collects after the press and shows the drift in the viewfinder |

- **Frame count.** Always automatic: 2 to 30, from noise, hand movement, scale and free memory (`mfsrAutoFrames`).
- **Motion.** Freeze uses the frames around the press. Blur collects 28 frames in a row after the press, about a
  second; Remove 16 frames a quarter of a second apart, about four. With fewer than three usable frames both become
  Freeze. The photo's description names the mode used.
- **Mosaic.** Recognised from the samples of every burst. Quad frames are kept as the sensor gave them and merged
  without a remosaic (RAW16; packed RAW10 and blocks larger than 2x2 are remosaiced first). The gain differences within
  a quad block and hot pixels are corrected before the merge. The base DNG is remosaiced afterwards.
- **Hold still, then move.** The status pill says "Hold still · 5/12" while frames are collected after the press, and
  "Captured · OK to move" as soon as all are in memory. An ordinary shot says so at once: its frames are from just
  before the press, unless the phone was still moving then. Processing goes on in the background.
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
  | Little memory | Fewer frames, nearest the base (Remove: spread over the burst); after a failed attempt four, then one |
  | GPU fails | Processor, much slower, with at most 16, 12 or 8 frames at 1×, 1.5× or 2× |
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
- **Memory.** One RAW frame is read at a time: 6 bytes per frame and sensor pixel, 4 per sensor pixel, 6 per output pixel
  (300 MB at 50 MP) and 256 MiB, within half of the available memory and at most 2.5 GiB.
  The GPU delivers finished tiles straight into the photo; a second copy would take 800 MB at 50 MP.
- **White balance.** The frames are balanced with the base frame's neutral point before merging and unbalanced after,
  so the DNG still holds sensor colours. The kernel shares fine detail between the colours; without this every edge
  was tinted green (phone, 1 January 2027; simulated false colour 4.8% without, 0.4% with, on Bayer data).
- **Colour.** One colour map is made from the whole burst first, the same way for every mosaic, and taken off each
  sample while brightness is merged (`Tint.h`). Without it the mosaic shows as dots on coloured edges. At an edge the
  colours are taken to change in the proportion measured around it.
- **Lens colour fringes.** Red and blue land beside green on many lenses, in the base DNG too. The shift is measured from each
  burst and every sample used where it belongs; without agreement nothing is corrected (`Fringe.h`). The base DNG keeps it.
- **Blown highlights.** Around clipped places the colours reach white together during the merge (`Shoulder.h`).
- **Out of focus.** Where the photosites under one lens of a quad sensor look past each other, the shift is measured from
  the photo and each sample used where it looks (`Halves` in `Reference.h`).
- **Changing lens while it works.** MFSR runs from the saved burst, never from the camera's buffers, so the viewfinder and
  the next photo only wait until the burst is saved.
- **Processor and GPU.** Reading, aligning, the colour map and the deblur use the processor's cores, the reconstruction
  the GPU. The description lists the time of each.
- **Hot pixel correction.** Quad frames are always repaired, whatever the setting. Ordinary Bayer frames always get the
  camera's own list; the setting adds defects found by comparing the burst's frames.
- **Blurred frames** are left out while enough sharp ones remain. The reference is the newest frame before the press, or
  a clearly sharper one within 0.25 s. If the phone settled only just before the press, new frames are taken after it.
- **Exposure.** Frames within 5% of the base frame's exposure are scaled to it; others are left out.
- **No focus or exposure lock in ordinary shots,** the same as Rexture: the frames were buffered before the press.
  Collecting after the press locks the app's and the camera's auto exposure, and holds continuous focus where it was
  (`setCollectionHold`).
- **Blur of the merge.** Undone on brightness, never past the scene's own contrast, and not where it would only
  sharpen noise (`Deblur.h`).
- Captures journaled by the first MFSR build carry no scale and are finished at 1×.

## Code

| Part | Path |
| --- | --- |
| CPU reference, alignment, deblur | `native/multiframe/merge_mfsr/{Reference,Alignment,Coverage,Deblur,Tint,Shoulder,Fringe}.cpp` |
| The drawing, GPU and processor | `native/multiframe/merge_mfsr/Draw.{h,cpp,glsl.inc}`, `DrawGpu.cpp` |
| Earlier GLES kernel, for tests and benchmarks | `native/multiframe/merge_mfsr/Freeze.{h,cpp,glsl.inc}` |
| RAW16 adapter, app step and output metadata | `app/src/main/cpp/capture/multiframe/frame_sr/` |
| Call site | `app/src/main/cpp/capture/multiframe/mfsr/MfsrCaptureJob.cpp` (`runMfsr`) |
| Settings, lens rule, automatic frame count | `settings/model/Mfsr.kt` |
| Settings sent at the press | `integration/MultiframeWire.kt` → `capture/multiframe/MultiframeWire.h` |
| Collection after the press, gyroscope | `integration/MfsrCollection.kt`, `integration/HandMotion.kt` |
| Viewfinder | `ui/viewfinder/MfsrViewfinderOverlay.kt` |
| Quad rows into the frame ring | `quadRows` in `pipeline/RawCpuUploadPool.cpp`, `MultiframeFrameRing` |
| Host replay and benchmark | `tools/frame_sr/`; detail against enlarging: `tools/frame_sr/resolution/` |
| Phone benchmark APK | [gpu-tests/freeze](../gpu-tests/freeze/README.md) |

`capture/multiframe/mfsr/` is the app's existing Rexture and HDR+ merge job; MFSR is one step inside it.

```sh
bash native/multiframe/merge_mfsr/run_freeze.sh   # shader variants against the CPU reference (Linux, Mesa)
bash native/multiframe/merge_mfsr/run_draw.sh     # the app's drawing, GPU against processor
bash tools/frame_sr/build.sh                      # CPU journal replay
bash tools/frame_sr/build_gles.sh                 # then tmp/s17/replay_gles
```

## What the research established

All synthetic. None of it shows optical resolution gain or handheld success on a phone.

- With a sharp lens, 2× from 12 frames is closer to the scene than an enlarged flawless 12 MP photo, on text, asphalt
  and labelled cloth, and holds detail that photo cannot. With a soft lens it only lowers noise
  ([Stage 24](../native/multiframe/merge_mfsr/STAGE24.md) has the numbers).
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
2. Stage 28 on the phone: blown edges, glinting foliage, processing time and heat; then Blur and Remove. The log line
   `MULTIFRAME_RING_QUAD` shows that the original rows arrive, `FRAME_SR ... mosaic=quad` that they were merged.
   Then the false colour that stays on fine text, and bare repeating patterns (Stage 24).
3. The 20x base DNG has serrated edges, probably from the sensor's shared lenses
   ([Stage 27](../native/multiframe/merge_mfsr/STAGE27.md)). Whether to correct it in the base is the owner's choice.
4. Real-scene comparisons with Rexture: text, motion, highlights and seams. Then tune the automatic frame count,
   whose noise target and movement floors are estimates.
5. Cancel MFSR when the capture service shuts down (the aligner and kernel accept a flag; nothing sets it yet).
6. Speed and heat: move alignment and the colour map from the processor to the GPU. RawLens does and is several times faster
   ([Stage 28](../native/multiframe/merge_mfsr/STAGE28.md)). Vulkan by itself gains little.
7. Soft photos on the Vivo X300 Ultra at 170 and 340 mm. The owner deferred this on 2 January 2027.

The version goal mentioned for this is 0.4.0. Bump it when the phone photographs confirm MFSR is usable, not before.

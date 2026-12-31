# Multiframe super resolution (experimental)

The durable record of the MFSR work: goal, constraints, where the code is and what comes next. Stage reports with
the detail are in [native/multiframe/merge_mfsr](../native/multiframe/merge_mfsr/).

**In the app as an experimental choice** (Multiframe → Merge Algorithm → MFSR, Stage 21). It has not taken a real
photograph on a phone yet; see [Next](#next).

## Goal and constraints (from the owner)

- Real photographic detail and lower noise, first for static handheld scenes and text. No learned models and no
  generated detail. Prefer rejecting a frame to inventing detail.
- Keep the base DNG, colour, geometry, crop, calibration and the existing HDR+ Quality and Rexture paths unchanged.
- Ordinary Bayer, 8 to 16 MP input, at most 12.5 MP output. 1×, 1.5× and 2× are centred field-of-view choices with
  output near native dimensions. 50 MP and quad layouts are outside this work. Sensors above 12.5 MP that are
  otherwise eligible still need a sizing rule.
- Below about 6 GB total working memory including camera and GPU. No root.
- Targets: Vivo X300 Ultra and Oppo Find X9 Ultra, 14 to 460 mm equivalent, ISO 50 to 12800. Handheld trials may
  use 1/4 s on wide lenses, sparingly at 35 mm, and prefer 1/8 s or faster on tele. Count a crop once. Do not
  hard-code an OIS policy.
- Menu: Multiframe → Merge Algorithm → MFSR. 1.5× was favoured as default. Freeze uses the reference frame for
  moving areas; Blur and Remove are research modes.
- Above 12.5 MP: the output cap is 12.6 MP, so that 4096 × 3072 readouts count as the 12.5 MP class.

## In the app

- **Zoom comes from the framing guide.** A 1.5× or 2× frameline (or a stronger one) makes MFSR reconstruct that area
  at close to full resolution; the composition crop keeps only what is left (a 1.8× guide becomes 1.5× pixels plus a
  1.2× crop). No guide, or a JPEG saved uncropped, means 1×: nothing is cropped that the user did not frame. There is
  no separate zoom setting.
- With a zoom above 1× the merged DNG holds only the framed area. The base DNG keeps the whole frame, if Save Base
  DNG is on.
- **Fallback.** MFSR only reads the saved burst. When it declines or fails, Rexture merges the same burst and the
  photo description says why (`MFSR not used: …`).
- It declines for: quad or bracketed captures, a raw dump request, merges that need strips, frames outside 8 to 16 MP,
  too few frames at the reference's exposure (4; 8 for 2×), too little sub-pixel movement, too little free memory, or
  no GLES 3.1.
- **Memory.** It reads one RAW frame at a time and plans 6 bytes per frame and crop pixel, 16 bytes per sensor pixel
  and 256 MiB, within half of the available memory and at most 2.5 GiB. It takes the frames nearest the base if all
  do not fit.
- **A crash does not loop.** A marker file beside the saved burst is written before the attempt; if the process dies,
  the recovered capture goes straight to Rexture.
- **Metadata.** The output is a normal Bayer frame whose sensor geometry, lens shading map, lens distortion model and
  EXIF focal length follow the crop. The DNG noise profile is measured from the output. Listed and calibrated hot
  pixels are repaired in each frame before reconstruction.
- Exposure differences are not normalised: frames that differ from the base's exposure are left out.

## Code

| Part | Path |
| --- | --- |
| CPU reference and alignment | `native/multiframe/merge_mfsr/{Reference,Alignment,Coverage}.cpp` |
| GLES 3.1 kernel and variants | `native/multiframe/merge_mfsr/Freeze.{h,cpp,glsl.inc}` |
| RAW16 adapter, app step and crop metadata | `app/src/main/cpp/capture/multiframe/frame_sr/` |
| Call site and fallback | `app/src/main/cpp/capture/multiframe/mfsr/MfsrCaptureJob.cpp` |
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
  four usable frames. Otherwise the adapter declines and publishes nothing. There is no automatic reframe.
- At a fixed shutter in simulation, 30 frames against 12 cut median flat noise 38.5% and texture error 1.4%. 32
  added almost nothing over 30. Fine-detail passes did not change with count. Keep 12 as the short default and offer
  24 or 30 for static low light. At 1/8 s, 30 exposures alone take 3.75 s.
- Host CPU reconstruction of the 12-frame 2× fixture takes over a minute on a busy machine; GLES matches it within
  one 12-bit code.
- Spectral and regional refinements (Stages 10 to 15) are research and are not in the GLES path.

## Next

1. First photographs on the two target phones: framing (compare the merged DNG with the base DNG), orientation,
   colour, lens shading in the corners, distortion correction, processing time and the fallback reasons.
2. Taking another photo while MFSR processes: it holds the burst's ring frames for longer than Rexture does.
3. Real-scene comparisons with Rexture: text, motion, highlights and seams.
4. Cancel MFSR when the capture service shuts down (the aligner and kernel accept a flag; nothing sets it yet).
5. Move to Vulkan only if GLES proves too slow or unstable inside the app.

The version goal mentioned for this is 0.4.0. Bump it when the phone photographs confirm MFSR is usable, not before.

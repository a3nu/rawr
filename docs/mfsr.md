# Multiframe super resolution (experimental)

The durable record of the MFSR work: goal, constraints, where the code is and what comes next. Stage reports with
the detail are in [native/multiframe/merge_mfsr](../native/multiframe/merge_mfsr/).

**Not in the app yet.** No settings entry, capture dispatch or save path calls it. Both CMake options
(`RAWR_FRAME_SR_PROTOTYPE`, `RAWR_FRAME_SR_GLES`) are off by default.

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
- Proposed menu: Multiframe → Merge Algorithm → MFSR. 1.5× was favoured as default. Freeze uses the reference
  frame for moving areas; Blur and Remove are research modes. No final settings contract yet.

## Code

| Part | Path |
| --- | --- |
| CPU reference and alignment | `native/multiframe/merge_mfsr/{Reference,Alignment,Coverage}.cpp` |
| GLES 3.1 kernel and variants | `native/multiframe/merge_mfsr/Freeze.{h,cpp,glsl.inc}` |
| RAW16 adapter | `app/src/main/cpp/capture/multiframe/frame_sr/` |
| Host replay and benchmark | `tools/frame_sr/` |
| Phone benchmark APK | [gpu-tests/freeze](../gpu-tests/freeze/README.md) |

`capture/multiframe/mfsr/` is the app's existing Rexture and HDR+ merge. It is not this work.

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

1. Use `exact_combined` (variant 22): same output as the control and 1.5 to 3.3 times less GPU time on both
   target phones ([results](../native/multiframe/merge_mfsr/STAGE20.md#phone-results)). The adapter's default is
   still the control until the app selects it.
2. Run alignment on several threads. It is single-threaded and takes 2 to 13 s on the phones.
3. Integration: capture dispatch, memory admission, fallback to the saved base frame, lens shading, distortion and
   DNG metadata, hot-pixel order, concurrent captures, composition and aspect interaction, menu persistence. No
   silent loss of a DNG and no change to the framing the user chose. The adapter rejects shading maps today, so the
   first phone photograph depends on that item.
4. Real-scene comparisons: text, motion, highlights and seams.
5. Move to Vulkan only if GLES proves too slow or unstable inside the app.

The version goal mentioned for this is 0.4.0. Bump it when MFSR is usable in the app, not before.

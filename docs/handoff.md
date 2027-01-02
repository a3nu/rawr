# Handoff

The current state for whoever picks this up next. Replace outdated lines instead of appending a diary; history
belongs in Git and [CHANGELOG.md](../CHANGELOG.md).

## State (1 January 2027)

- `main` is at 0.3.6.1 (versionCode 38), published as a signed release, tag `rawr-frame-v0.3.6.1`.
- The published APK was checked: checksum, v2 signature, version. Release signing certificate SHA-256, which every
  later release must match: `8f5b5820de343f92142959050ce80c52ce9c7465f2af121c9fb5c31fed51aa13`.
- The owner shoots Rexture 8-frame merges. Judge image changes on that first.

## MFSR (experimental, in the app)

Branch `claude/relaxed-brahmagupta-xdacuo` carries the MFSR work through Stage 28; see [mfsr.md](mfsr.md). It
keeps the lens's whole view: 12.5 MP frames become 12.5, 28 or 50 MP at 1×, 1.5× or 2×, never a crop. It is a
merge of its own with its own settings, runs only on marked lenses, never hands over to Rexture and writes linear
DNGs. The owner signed this design off.
The owner's first test gave instant 12 MP photos: the engine
refused the longer settings list those builds sent (37 values, 34 known) and used its defaults, so Rexture merged, and
HDR+ and the multiframe options were ignored too. Fixed; `tests/fixtures/multiframe_wire.txt` now checks both sides.
A refused list logs `MULTIFRAME_SETTINGS_REJECTED`. The second test worked at 50 MP: green edges on 2x (merged without
white balance; fixed, not yet seen on a phone), jagged lines on 6x (quad frames converted to Bayer first), 20x good.
Stage 24 answers the jagged 6x: quad frames are merged as the sensor gave them. It also undoes the merge's own blur,
drops the manual frame count, says when the phone may move, and locks focus and exposure while collecting after the
press. The third test, with Stage 24: purple base DNGs, dots on coloured print at 2x, blur and softness at 6x, patterns
at 20x. [Stage 25](../native/multiframe/merge_mfsr/STAGE25.md) explains and answers each. The fourth test, with Stage 25: better at every zoom, but jagged coloured edges, patterns on
packaging, a frozen viewfinder on a lens change while MFSR works, and slow.
[Stage 26](../native/multiframe/merge_mfsr/STAGE26.md) answers those. The fifth test: mostly fixed, but foliage in wind,
out-of-focus foliage and blown highlights look wrong, and 20x is poor already in the base DNG.
[Stage 27](../native/multiframe/merge_mfsr/STAGE27.md) answers those and adds the Blur and Remove modes. Its first phone
build (7) crashed on movement near the picture's edge. The sixth test, with build 8: urban scenes good at 2x and 6x;
coloured artifacts on blown edges, specks in foliage, 27 to 61 s per photo and a hot phone; the X300 Ultra at 170 and 340 mm is
soft (deferred by the owner). [Stage 28](../native/multiframe/merge_mfsr/STAGE28.md) answers the first three with build 9,
which **has not run on a phone**.
Base DNGs saved by the Stage 24 build hold intact quad samples labelled as Bayer.
Next: the same shots with Stage 28 and the `Time:` line of each, and the 0.4.0 bump once the photographs look right.

Cloud build notes: the SDK hosts are allowed in the owner's Default environment. Maven Central answered HTTP 429;
`https://maven-central.storage-download.googleapis.com/maven2/` through a `-I` init script outside the repository
worked. The app build also needs a JDK 17 toolchain. Robolectric fetches from Maven Central too: set the test system
properties `robolectric.dependency.repo.url` and `robolectric.dependency.repo.id` in the same init script. Host tests
need `libvulkan-dev` and `glslc`. If Vulkan tests stop with an illegal instruction, set `MESA_SHADER_CACHE_DISABLE=true`.

## Phone checks not yet reported

- [ ] Quick presses: all shots save and each description shows `Frames:` above 1.
- [ ] Force stop while processing: the recovered JPEG keeps its look, P3 and crop.
- [ ] One sensor calibration, if used.

## DNG noise measurements

The owner found 0.3.6.1 grainier than an older shot. Measured on one 50 MP night scene (8-frame merge and its
single-frame DNG, white wall, per pixel):

| Colour | Single frame | 8-frame merge | Measured variance / merged `NoiseProfile` |
| --- | --- | --- | --- |
| Red | 16.7% | 8.8% | 0.95 |
| Green | 20.0% | 12.1% | 1.02 |
| Blue | 16.2% | 9.7% | 1.02 |

- The merged `NoiseProfile` is accurate. Keep it measured from the merged mosaic.
- 0.3.3 copied the single-frame sensor profile into Rexture merges, so editors smoothed them much more. That
  explains much of the difference in look; the scenes also differed (smooth wall against foliage and paving).
- The camera's own single-frame profile is off on this phone (measured / tag: red and blue 0.36, green 1.35).
- Open: green noise variance falls about 2.7x over eight frames, red and blue about 3x to 6x, all short of 8x.
  A 3-frame merge from 0.3.3 also gained least in green (lossy copies, one patch). Cause not investigated.
- 0.3.4 replaced upstream's "Long Frames" option with "Bracket" without carrying the setting over. The owner had
  Long Frames off.

## Known gaps

- No test covers the fallback noise profile of bracketed merges (`MfsrCaptureJob.cpp`).
- Host tests that also fail on unmodified 0.3.6 in a Linux cloud container (software Vulkan):
  `renderer_bayer_bin`, `camera_session_policy`, `vendor_gate_preset`, `raw_still_capture_manager`,
  `ultrahdr_map_fit`, `mov_muxer`, `camera_profile`, `raw_denoise_shading_vulkan`,
  `multiframe_site_chroma_bias_vulkan`, `raw_reader_drain`. Some only trip over `-Werror` with GCC 13: after changing
  a lens profile, build `camera_profile_test` without it and run it.
- CI debug builds are signed with a new key each run unless the repository secrets in
  [build.md](build.md#debug-signing) are set, so installing one over another needs an uninstall.

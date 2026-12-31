# Handoff

The current state for whoever picks this up next. Replace outdated lines instead of appending a diary; history
belongs in Git and [CHANGELOG.md](../CHANGELOG.md).

## State (31 December 2026)

- `main` is at 0.3.6.1 (versionCode 38). The last signed release is 0.3.6.
- 0.3.6.1 passed the Android unit tests and debug build in GitHub Actions.
- **It has not been tested on a phone.** No DNG from it has been compared with 0.3.6.

## Before a signed 0.3.6.1 release

- [ ] Daylight shot: DNG and JPEG save, the crop is right in the raw editor, nothing looks different from 0.3.6.
- [ ] Quick presses: all shots save and each description shows `Frames:` above 1.
- [ ] Night scene on a tripod, about 1 s exposure: merged DNG against 0.3.6 for noise, smearing and detail.
- [ ] Force stop while processing: the recovered JPEG keeps its look, P3 and crop.
- [ ] One sensor calibration, if used.

## Known gaps

- No test covers the fallback noise profile of bracketed merges (`MfsrCaptureJob.cpp`).
- Host tests that also fail on unmodified 0.3.6 in a Linux cloud container (software Vulkan):
  `renderer_bayer_bin`, `camera_session_policy`, `vendor_gate_preset`, `raw_still_capture_manager`,
  `ultrahdr_map_fit`, `mov_muxer`, `camera_profile`, `raw_denoise_shading_vulkan`,
  `multiframe_site_chroma_bias_vulkan`, `raw_reader_drain`.
- CI debug builds are signed with a new key each run unless the repository secrets in
  [build.md](build.md#debug-signing) are set, so installing one over another needs an uninstall.

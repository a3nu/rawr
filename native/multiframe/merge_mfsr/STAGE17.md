# RAWR Frame MFSR Stage 17

Host-only saved-journal replay for the reconstructed v0.3.6 snapshot used in Stage 16. The snapshot predates Rexolution. No Android dispatch, APK, settings registration or learned model is included.

Choose one patch. full.patch includes research, adapter and replay from the v0.3.6 baseline without those changes. stage17-only.patch adds replay for a tree with both Stage 16 research and the FrameSr adapter installed. Check the chosen patch against your checkout first. The full patch passed an index application check against the tracked baseline files.

From the repository root on Linux with GCC supporting C++20, Bash and uv, use a fresh output directory for each run.

```bash
git apply --check /path/to/full.patch && git apply /path/to/full.patch
bash tools/frame_sr/build.sh
run=$(mktemp -d tmp/replay.XXXXXX)
tmp/s17/replay fixture "$run/test.job"
tmp/s17/replay "$run/test.job" "$run/test.dng" 4 230
uv run --no-project python tools/frame_sr/check_fixture.py "$run/test.dng"
```

The last two replay arguments are twice the scale (2, 3 or 4) and equivalent focal length in mm. Only the 2× synthetic fixture is covered by the tag checker. Use trusted copies of matching private CaptureJob journals. The tool does not import .rzsl or ordinary DNG sequences. It rejects lens shading maps, mixed lenses, nonstandard CFA blocks and weak support. The host build uses a Vulkan header stub and CPU processing. Capture composition is reset, app distortion correction disabled and single-frame noise data cleared for a reconstructed mosaic. Real camera geometry, shading, EXIF zoom, colour and viewer compatibility still need validation before field use.

## Evidence

The included test.dng is a synthetic sinusoidal pattern with subpixel translations, no scene motion or added noise. A 12-frame BGGR journal at 4080 × 3060 gave eight usable frames at 2×. TinyDNG decoded the lossless JPEG payload byte-for-byte. A separate Python TIFF reader checked 12 tags. Invalid scale, existing output and truncated journal were rejected. See replay.txt and tags.txt. Timing includes reading the journal, merging, encoding, verifying and writing. It excludes fixture generation. This measures transport fidelity and host cost only. It cannot establish actual detail recovery or device performance.

Next work is to profile the CPU reconstruction, handle cropped camera calibration, compare against real bursts and connect the Android capture and save path with cancellation and fallback.

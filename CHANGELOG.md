# Changelog

RAWR Frame versions, newest first. Add a short entry here with each user-visible change; details go in
`docs/releases/`. Signed APKs are on [GitHub Releases](https://github.com/a3nu/rawr/releases).

## Unreleased

- New experimental merge: **Multiframe → Merge Algorithm → MFSR**, super resolution from hand movement, without AI,
  for in-sensor zoom lenses and lenses with no 48/50 MP output. It keeps the whole view and turns 12.5 MP frames into
  a better 12.5 MP photo (1×), about 28 MP (1.5×) or about 50 MP (2×). Its own settings: scale, motion
  (Freeze, Blur like a long exposure, or Remove passers-by), strict frame selection and an alignment aid; the frame count follows the scene. It reads the original data of quad sensors,
  leaves out blurred frames, corrects the lens's colour fringes, and the viewfinder says when to hold still and when the phone may move. The merged DNG
  holds all three colours for every pixel. On other lenses Rexture merges and the viewfinder says so.

## 0.3.6.1

- Quick successive presses no longer fall back to a single frame.
- Recovered bursts keep their look, Rexture colour setting and camera level.
- Merged DNGs of night scenes carry a better measured noise profile.
- Pending captures saved by 0.3.6.1 cannot be read by 0.3.6 (capture journal v35/v36).

[Release notes](docs/releases/v0.3.6.1.md)

## 0.3.6

- Automatic hot pixel correction analyses every captured frame (Bayer Rexture and HDR+ Quality).
- New **Multiframe → Rexture Quality** controls; performance options are opt-in.
- Selected upstream imaging and multiframe performance updates.

[Release notes](docs/releases/v0.3.6.md)

## 0.3.5

- Optional automatic hot pixel correction for single-frame JPEGs and compatible merges.
- Per-lens sensor calibration, with optional calibrated correction of base DNGs.
- OPPO Find X9 Ultra: 50 MP photo routes use the normal multiframe limit.

[Release notes](docs/releases/v0.3.5.md)

## 0.3.4

- Manual ISO and shutter adjustment in Default, 1/3, 1/2 or full-stop steps.
- Memory Recall works with the experimental Rextone Engine.
- Upstream imaging updates: experimental Rexture bracketing, measured merged DNG noise profiles,
  chroma denoising, per-lens colour matrix selection and Ultra HDR gain-map fitting.

[Release notes](docs/releases/v0.3.4.md)

## 0.3.3

- OPPO Find X9 Ultra: 14 mm ultrawide distortion correction and a Recommended RAW profile.
- Memory Recall (MEM) on the Fn shortcuts; backup and restore cover Frame's composition settings.
- Upstream updates: detail sharpening, chroma denoising, sRGB/Display P3 JPEG, backup and restore.

## 0.3.2

- Hybrid OVF/EVF viewfinder.
- Screen Brightness Boost.
- Preview geometry and AF/AE stability fixes.

## 0.3.1

- Horizon electronic level and configurable Fn1/Fn2 shortcuts.
- Reorderable composition presets that can be disabled individually.

## 0.3.0

- Independent aspect-ratio and composition framing engine, combined with per-lens crops.
- Reversible DNG composition metadata; optional JPEG and Ultra HDR cropping.

## 0.2.1 (preview)

- More frameline styles; crop range 1.05×–2.00×.

## 0.2.0 (preview)

- First public preview: framelines, per-lens crop presets and reversible DNG cropping.

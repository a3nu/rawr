# Upstream integration

RAWR Frame is a fork of [RAWR](https://github.com/adityawarmanfw/rawr). It takes upstream changes one at a time.
It has its own composition engine, hot pixel correction and Rexture quality controls, and its own capture
journal history, so **do not merge `upstream/main`** (it conflicts in dozens of files). Cherry-pick instead.

## Included

| Upstream | Notes |
| --- | --- |
| Up to [80e39487](https://github.com/adityawarmanfw/rawr/commit/80e39487) (#260) | Selectively; most of #257 was left out. |
| [4bd0dd49](https://github.com/adityawarmanfw/rawr/commit/4bd0dd49) (#267) | Saved-burst Quad Merge flag. |
| [79556b2](https://github.com/adityawarmanfw/rawr/commit/79556b2) (#261) | Added settings are Frame's journal v35/v36, not upstream's numbering. |
| [ccea7c2](https://github.com/adityawarmanfw/rawr/commit/ccea7c2) (#268) | Frame applies the highlight scale once to the fallback noise profile. |

## Not included (last reviewed December 2026)

| Upstream | Why |
| --- | --- |
| #257 (most of it) | Frame has its own full-burst hot pixel correction and calibration. |
| #262, #266 | Burst dumps as `.craw` instead of `.rzsl`. |
| #263, #264 | CPU-readable multiframe ring and a refactor of the frame routes. |
| #265 | JPEG corruption with Local tone on Adreno GPUs before the 800 series. The owner chose to leave it. |
| #269, #270 | Experimental Rexolution super resolution. Analysed, deliberately not merged. |

Nothing newer than #270 existed upstream on 31 December 2026. GitHub's "commits behind" counts upstream commits
that are not in this history. Cherry-picked changes get new IDs, so the count does not show what is missing.

## Before cherry-picking

1. Read the whole diff and say what it does to DNG output. Image quality outranks speed here.
2. Keep Frame's Rexture quality defaults; speed trade-offs are opt-in.
3. Check the compatibility points below. Upstream numbers these independently.
4. Run the host tests and compare the failures with an unmodified checkout.

## Compatibility traps

- **Capture journal** (`app/src/main/cpp/capture/persistence/CaptureJob.cpp`): saved captures outlive app
  updates. Never renumber or reorder. A new format gets the next magic pair (normal and acquisition), appends
  its fields at the end, and keeps every older reader. Upstream format IDs can collide with Frame's.
- **`MultiframeTuning`**: the journal stores it as raw bytes. Append fields only after the last one and add the
  previous size to the accepted sizes. Upstream fields must go after Frame's quality controls.
- **Tuning array** (Kotlin to JNI): indices 31–33 are Frame's quality controls. The accepted lengths are checked
  in two places in `NativeEngineJni.cpp`.
- **#269/#270**, if ever taken: upstream's memory reserve drops from 1536 to 768 MB, and #257 code they sit on
  (hot-pixel summing and removal) must be left out.

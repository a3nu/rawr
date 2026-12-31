# RAWR Frame v0.3.6 full-burst hot pixel correction

Base: Frame integration commit `8f7c8722` (source snapshot still versioned
0.3.5 before the release version bump). The detector implementation changes
no settings, profiles, calibration, single-photo algorithm, Rexture quality
controls or journal format.

## Design

- Selectively adapt the four rules of upstream RAWR #257 (`2e66597b`):
  spatially isolated outliers, dark surround, small groups and dim dots on
  the unaligned sensor-coordinate temporal image. The implementation is
  Frame-owned C++ CPU preprocessing, **not** a port of the GPU pipeline or
  the rest of #257. Credit to upstream RAWR contributors and Paulo Goncalves
  for the dark-surround rule. Preserve Frame's four-frame implementation as
  a test reference; do not run it in parallel with the new detector.
- Read all actual compatible, ordinary captured frames (minimum 3, journal
  cap 30; no 4-frame sampling limit). Normalize per actual phase/frame in
  10-bit-equivalent steps. Remove the single highest temporal sample before
  calculating the average, reducing one-frame impulse contamination.
  A very faint or rare intermittent defect may still fall below threshold.
- Use a conservative noise envelope from Camera2 S/O profiles when valid
  plus a robust dark temporal-difference estimate. Without a valid profile
  use the empirical estimate with additional safety margin; the existing
  merge noise-model default is fallback when too few dark samples exist.
  Green thresholds are stricter. Reject a strong same-phase neighbour in
  the dim-dot rule to protect thin lines/corners.
- Four bounded workers read positional windows from the immutable journal.
  At most 512 Ki pixels per owned band, plus up to 32 halo rows. Four
  two-float/RAW16 working bands are about 40 MiB maximum for width <=16384
  (small extra vectors, lists, and other camera pipeline allocations are
  additional). Neither the entire burst nor any extra full-sized GPU image
  is held for discovery. Site list sorted, unique, at most 200,000;
  overflow or invalid/read/resource failure produces no automatic repairs.
- Repair confirmed coordinates in every private upload before noise fit,
  alignment, and both merge algorithms' accumulation; union calibrated
  sites that pass the existing current-frame High recheck. Repair reads
  unchanged samples and excludes every selected neighbour. Preserve
  app-owned source journal, shared ring, and optional calibrated-only base
  DNG behavior. Even-start strip handling and metadata guards are unchanged.
- No new ISO/shutter gate. Existing ordinary Bayer eligibility stays
  unchanged: skip unsupported layout, Quad Merge, >56 MP, incompatible
  metadata, ladders, and intentional RAW dump. Off makes no new scan.
  Restore `FrozenBurst::quadMerge` on journal replay (upstream #267
  `4bd0dd49`); do not alter the native Quad repair algorithm.

## Host validation

See `tests/native/temporal_burst_defects_test.cpp`. The comparison uses the
actual legacy Frame detector and the actual candidate detector; for upstream
it uses an independent CPU translation of `rx_hot_find.comp` on equal-black
10-bit inputs with safe edge bounds, rounded integer dark-surround tests, and
deduplicated sites. It is a reference **not** a GPU run or a byte-for-byte
reproduction of every Vulkan/shader detail. All three candidates are
evaluated with Frame's sparse repair primitive (legacy retains its per-frame
recheck). The new candidate is evaluated with its actual burst repair policy.

The quality sweep consists of 288 synthetic 128x112 bursts: four scenes
(quiet dark, noisy dark, lit static texture, moving texture), 12 fixed
seeds each, 3/4/6/8/15/30 frames, eight targeted positions per burst
(strong/warm/intermittent/cluster), plus a single transient impulse.
This intentionally stresses weaknesses of the old voting policy and is not
a representative sensor dataset. Genuine rendered stars may be resolved into
several pixels; an unresolved stationary point cannot reliably be distinguished
from a defect in the mean alone. All non-target sites count as false
detections, including the one-off impulse (reported separately).

| Method | 288 bursts: detected / 2304 | Non-target detections | 48 15-frame bursts: detected / 384 | 15-frame non-target detections |
| --- | ---: | ---: | ---: | ---: |
| Legacy Frame | 299 (13.0%) | 0 | 48 (12.5%) | 0 |
| Upstream CPU reference | 1764 (76.6%) | 643 (263 impulses) | 332 (86.5%) | 120 (48 impulses) |
| Candidate | 1929 (83.7%) | 7 (0 impulses) | 357 (93.0%) | 0 |

Legacy is intentionally very conservative; its lower recall in this
stress test should not be read as an estimate for ordinary photos.
The candidate reduced aggregate mean-per-frame residual error at target
positions from 41,727.8 DN (legacy) and 12,557.1 DN (upstream reference)
to 6,300.6 DN, using the same repair primitive for comparison. These
measurements are synthetic RAW sample errors, not demosaiced image metrics.

Hold-out invariants independently include 16 CFA/bit-depth combinations
(10/12/14/16 bit, all four Bayer patterns) with no noise profile: zero
detected sites in the clean runs, all three injected stable sites detected
in each defective run. Additional cases exercise odd width and varying
normalization, all 15 frames read for every band, deterministic outputs
across workers, cluster crossing band boundary, mapped/automatic overlap,
strip repair, source preservation, Off, invalid layout/levels, short read,
noise-profile validation and candidate-flood fail-closing.

Full-resolution flat, sparse-defect journal smoke (local Linux host;
four worker detector, positional file reads, no actual camera/GPU merge;
timings are illustrative and depend on cache, CPU and scene):

| Resolution / frames | Legacy scan | Full burst scan |
| --- | ---: | ---: |
| 4080x3064 / 15 | 117 ms | 399 ms |
| 8160x6128 / 8 | 576 ms | 1157 ms |
| 8160x6128 / 30 | 471 ms | 1694 ms |

All four injected sites were found in each full-resolution smoke case.
Process peak RSS including test input generation and legacy full-frame scans
was ~169 MiB at the largest case; this is NOT app-level Android memory or the
new detector's isolated peak. The bounded band detector itself has substantially
smaller scratch storage than that. Full-burst I/O costs more than four-frame
discovery; real device latency may be considerably different.

Existing Bayer-defect and burst-voting native tests passed. Existing
calibration native test passed with the checked-in host Vulkan type stub and
a missing format enum supplied as a compiler define; no Vulkan calls were
executed. New test compiles at -O3 with -Wall -Wextra -Werror.

### Reproduce on a Linux host from repository root

The core test does not require Android or Vulkan headers:

```sh
mkdir -p tmp/hotpixel-tests
APP=app/src/main/cpp
g++ -std=c++20 -O3 -Wall -Wextra -Werror -pthread -I"$APP" \
  tests/native/temporal_burst_defects_test.cpp \
  "$APP/develop/BayerDefectCorrection.cpp" "$APP/develop/HotPixelCalibration.cpp" \
  -o tmp/hotpixel-tests/temporal
tmp/hotpixel-tests/temporal
tmp/hotpixel-tests/temporal --benchmark > tmp/hotpixel-tests/sweep.csv
tmp/hotpixel-tests/temporal --overflow
tmp/hotpixel-tests/temporal --scale tmp/hotpixel-tests
```

The last command creates temporary unlinked RAW files (up to ~3 GB disk)
to exercise journal-like positional reads. It is optional.

## Device acceptance

The host did not have the Android SDK/NDK or a handset GPU. The developer
subsequently built the Android debug APK and tested the detector on device.
In a normal OPPO Find X9 Ultra 70 mm 12.5 MP Rexture JPEG capture, the log
reported 15/15 frames scanned, 969 candidate coordinates, 180.4 ms discovery,
and 969 successful replacements per frame with no skips. The sum of the
per-frame repair timings was 37.9 ms; this is not total capture latency.
The developer reported a substantial visual difference in a covered-lens
On/Off comparison, and no obvious visual degradation in normal scenes.
50 MP DNG captures using both Rexture and HDR+ Quality also appeared normal
to the developer, including in lower light.

These observations are limited field tests, not a quantified proof of detail
preservation or real-world superiority over upstream. Thermal behavior and
broader devices remain unmeasured. Retain CPU processing for this release;
GPU acceleration remains a potential future optimization.

For future regression tests, start with the reported OPPO Find X9 Ultra, 70 mm, 12.5 MP, normal 15-frame
Rexture JPEG, correction On, no calibration map. Use the troublesome lighting
conditions if reproducible. Compare Off and On and inspect fine edges/points.
Log `HOT_PIXEL_MERGE` (including the NOISE and FRAME lines): expected
`method=temporal_trimmed_mean scanned=15 fullScans=1 status=0` for an eligible
15-frame burst; the actual captured count governs, not the UI request.
A well-lit scene, HDR+ Quality and an optional saved base DNG check are useful
short acceptance smokes before release. Prior calibration behavior is unchanged.

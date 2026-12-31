# RAWR Frame v0.3.5 — hot-pixel correction, stage 1

Development history: the four-frame Stage 3 discovery described below is
superseded in v0.3.6 by [full-burst temporal correction](hot-pixel-temporal-validation.md).
The legacy tests are retained for comparison.

Status: native foundation and source audit; **not a released feature**. This stage
does not alter any capture, preview, JPEG, DNG, merge, lens profile or settings
behaviour. Keep the app version at 0.3.4 until the feature and device validation
are complete.

## Pinned sources

| Project | Revision |
| --- | --- |
| RAWR Frame (versionName 0.3.4, versionCode 35) | `6f0ed3498a72b0998342349e35ab244f444389dc` |
| apos-fandango/rawr-xiaomi14u | `6ecad4399181c27760483b55552440bbe7ab38a2` |
| utalpt/rawr (xiaomi-17u) | `dd23082f8906fdd2af9f40ab45f609797c8d8efc` |
| matthew777777/RawLens | `d2aa5085b15764993c507afcec5cc55f1ce2396f` |

## What is already present

- `camera/CameraRequestControls.cpp` requests the Camera2 hot-pixel map and
  disables HAL hot-pixel processing for the applicable routing policy.
  Metadata reads a bounded coordinate list in active-array coordinates.
- `capture/single/SingleFrameCaptureDevelop.cpp` uses
  `develop/HotPixelConceal.cpp` on a copy of the Bayer plane before JPEG
  demosaic. The single DNG retains the stored RAW samples; provenance records
  the reported map count. Never treat the active-array coordinates as
  buffer coordinates after a crop, bin, remosaic or ISZ change without
  verifying the coordinate transform.
- `capture/multiframe/mfsr/MergeProcessor.cpp` sends the reference metadata
  list to the merge coordinator. `HdrPlusRecorder.cpp` applies it to the
  padded normalized alignment plane, not a universal per-frame correction.
- `imaging/QuadHotPixel.h`, `capture/BlockRemosaicGpu.cpp`,
  `capture/single/StillCfaRemosaic.h` and `session/SessionEngine.cpp` already
  support strict and steady 2x2 quad defect repair in the quad merge path.
  Do not replace or reinterpret it as Bayer. A stored Bayer plane after app
  remosaic is not the original sensor's Quad Bayer plane.

## Donor assessment

| Donor | Adopt | Do not transplant blindly |
| --- | --- | --- |
| X14U | Spatial hot/dead rule, same-phase sparse repair, warm/remosaic cluster detection on burst mean, learned-only single DNG policy | Global live rule setting, single-frame scans spawning overlapping worker pools, in-place GPU image writes, assumption that the lens label plus dimensions uniquely identifies RAW coordinates |
| X17U | Adjacent-pair detection, repeat-over-burst observations, warm mean concept; its Quad Bayer path is similar to Frame | Removed/legacy merge paths, Xiaomi-specific routes and unrelated UI or video changes |
| RawLens | Dark-frame calibration concept, 6-sigma noise-aware threshold and 75% repeat voting, covered-lens validation, per-camera/format/size key, promotion only after separate handheld bursts | Separate merge engine, packed RAW access already handled at Frame ingress, existing single-DNG policy (intentionally unmodified), map key missing explicit origin/mode, direct non-atomic file write / incomplete index validation |

Relevant source: X14U `app/src/main/cpp/develop/HotPixelConceal.cpp`,
`HotPixelRule.h`, `HotPixelLearn.cpp`, `HotPixelMemory.cpp`,
`native/multiframe/merge_rexture/shaders/rx_{defect_patch,defect_list,hot_mean}.comp`,
`encoding/dng/DngMetadataAdapter.cpp`; X17U equivalents and
`imaging/QuadHotPixel.h`; RawLens
`app/src/main/java/com/matthew/rawlens/denoise/HotPixelMap.kt`,
`camera/RawCameraController.kt`, and `merge/MergeInputStaging.kt`.

The X14U DNG adapter corrects learned sites in a private packed copy for eligible
singles; its optional FixBadPixelsList opcode is disabled by default due to
reported Android gallery incompatibility. Do not introduce that opcode in Frame.
The X14U GPU patch shader reads/writes the same image during the same dispatch;
adjacent sites can read a concurrent write. Its app-owned ring copies are not
sufficient ownership guarantees in Frame: `FrozenBurst` pins live ring images
while the acquisition journal and CPU flow alignment may read them. Stage 3
must patch private merge inputs or integrate separate detection and correction
passes where the already-owned normalized/scratch plane is safe. A frame may
be reused by another capture. Do not alter retained acquisition/journal bytes.

## Stage 1 core

`develop/BayerDefectCorrection.{h,cpp}`:
- accepts only verified, tight little-endian Bayer RAW16, with explicitly
  supplied actual CFA block and row-major phase black levels; unknown/non-Bayer
  layouts fail closed;
- uses X14U-derived Low/Medium/High rules, phase-normalized signal thresholds,
  isolated hot/dead detection and mutually validated adjacent pairs inspired by
  X17U; wider adjacent-neighbour checks are conservative Frame adaptations;
- scans the original samples, uses at most four workers and caps candidates at
  200,000; an overflow/resource failure gives no partial list;
- repairs a caller-owned Bayer plane using a median of clean same-phase sites;
  known warm clusters use a radius-four ring, with a radius-six fallback;
  every mapped defect is excluded from neighbour sampling;
- computes all sparse replacements before modifying any bytes; invalid
  coordinates, wrong layouts and capacity failures leave the plane unchanged.
  No full-frame scratch copy is allocated by the core.

The scan is a **candidate** detector, not a way to prove all defective sites.
A genuine point source may be indistinguishable from a hot pixel. The core
does not learn, calibrate, or independently classify warm clusters.
No code from RawLens is imported at this stage.

## Stage 2: single-frame JPEG integration

- Settings > Image > Hot pixel correction: Off / Low / Medium /
  High (Off by default). The setting is persisted by DataStore and frozen into
  the shutter-time capture request. It is not a Camera2 hot-pixel mode.
- Use the actual post-ingress Bayer plane and per-frame effective white level
  with phase-reordered black levels. Require a recognized Camera2 Bayer CFA.
  Unknown CFA/invalid data/over-capacity scans skip the optional stage.
- Scan after the existing HAL-map concealment, before all photo demosaic
  methods. Hot/warm candidates only; automatic dead-pixel detection is not
  enabled. The correction is private to the JPEG and never changes the RAW
  payload of the DNG, the live view, Renderer, native block-CFA repair, or
  multiframe merge. No full-plane copy on the auto path unless candidates
  exist; reuse the existing HAL private copy where possible.
- At most four scanner workers; a 50 MP private RAW16 copy is approximately
  100 MB. Latency/memory and false-positive rates must be checked on phones;
  real isolated highlights and stars may be mistaken for defects.
- New capture journals v29/v30 store the selected level; prior versions
  load with Off. Drain pending captures before downgrading to a build that
  does not understand v29/v30. Existing settings backups remain compatible
  through the new optional preference key; older backups default to Off.
- Diagnostics: `HOT_PIXEL_AUTO` logs sensitivity (1/2/3), status (0 OK,
  1 disabled, 2 invalid input, 3 unsupported CFA, 4 candidate limit,
  5 resource failure), candidates, fixed, skipped and processing milliseconds.
  Off does not emit an automatic-scan line. The existing HAL log is unchanged.
- Host tests cover copy-on-write, Off, unsupported CFA, clean images, reused
  private buffers and journal version recovery. Android build, real-camera
  image quality, and device latency remain acceptance tests.

## Stage 3: bounded private Bayer merge input correction (preview)

Status: host-tested integration patch; Android build and device validation
pending. Same Off/Low/Medium/High preference as Stage 2, no ISO gate or
base-DNG switch. The selected level is frozen with each capture, including
DNG-only jobs. Journals v31/v32 retain the v29/v30 byte layout but distinguish
opt-in merge intent; old v29/v30 single jobs retain their level, old burst jobs
recover with automatic merge correction Off. Drain pending jobs before
downgrading to an earlier journal reader.

- For ordinary ReTexture and HDR+ Quality Bayer bursts (3+ distinct frames,
  <=56 MP), use the existing durable journal/lazy-upload route even when a
  live-ring merge would otherwise run. This costs some extra storage/load
  latency and intentionally omits the live CPU-alignment trial so alignment,
  noise fit, accumulation, reference restoration and both merged outputs see
  the same corrected private inputs. Off retains the original live/async route.
- Compare only frozen camera/lens/context, resolved Bayer phase, geometry,
  crop, white-level source and similar actual ISO/exposure (max/min <=1.25);
  reject incompatible or unknown metadata. This is burst-local only: never
  persist or learn inferred coordinates from a journal.
- Pick at most four frames, including the reference and spread companions.
  Require three votes. For three samples, one full scan seeds the result;
  for four, two full scans seed a union. Sparse rechecks of the remaining
  sampled frames are sufficient to find every possible 3-vote site. A clean
  seed set short-circuits. One temporary plane at a time, at most 112 MB;
  candidate storage is bounded. The normal camera levels are read from the
  stored frame's actual merge normalization, not the sensor's original CFA.
- Recheck those voted sites in each current private RAW16 upload, then
  perform sparse same-phase median repair. Do not repair a currently clean
  sample just because it was a candidate in another frame. Both direct
  journal-to-mapped-staging and legacy buffered upload paths use the same
  code. No full-frame copy per companion or new GPU image. On an optional
  scan failure, continue normal merge; on per-frame optional repair failure,
  upload that frame unchanged. Existing HAL and quad paths remain untouched.
- For strip merges under the cap, translate the full-frame coordinates to
  the even-start window; skip its artificial six-row edges, where the
  overlapping strip's interior provides the output. No second automatic
  scan when a stitched Bayer result is developed for JPEG.
- Preserve journal and ZSL bytes. If repair is planned, saved base DNG is
  always read from the original journal regardless of debug copy policy;
  never substitute a potentially corrected GPU reference on read error.
  No single-frame DNG or base-DNG correction in this stage.
- Skip native Quad Merge, live exposure ladder/bracket route, raw RZSL dump,
  two-frame bursts, unknown/mixed metadata and >56 MP readouts. The prior
  processing is retained for these paths. Do not treat repeated scene points
  (e.g. tripod stars) as proven sensor defects. A three-vote map is transient
  and conservative but can still contain false positives and miss blinking
  defects. Future calibrated maps address that limitation.

Android logcat diagnostics (RawrCamNative):
- HOT_PIXEL_MERGE_ROUTE: private_journal vs skipped/baseline route.
- HOT_PIXEL_MERGE: sensitivity, reason, status (Stage 2 enum), sample frames
  examined, fullScans (1 or 2), candidate vote count, confirmed burst-local
  sites and time. Confirmed denotes three votes, not proven sensor defect.
- HOT_PIXEL_MERGE_FRAME: frame index, row window, status, repaired/skipped
  pixel count and time. Absent when no voted sites. Counts per window may
  overlap on strip merges. These are Android logcat, not the single-JPEG
  internal validation file.

Initial device acceptance: 50 MP primary with a covered lens, fixed exposure
and six frames, ordinary ReTexture, Save Base DNG and DNG+JPEG. Compare Off
and High, verify output/base DNG counts and HOT_PIXEL_MERGE lines. Repeat with
HDR+ Quality and DNG-only, then a low-ISO textured scene. Check latency, saved
base DNG consistency, strip path if applicable, and Off regression. Test
12.5 MP and other compatible lenses before declaring Stage 3 validated.

Host tests: burst_defect_correction_test covers bounded vote discovery,
missing seeds, transient rejection and per-frame recheck, original byte
preservation, strip window mapping, invalid/mixed metadata and scan errors.
capture_job_test covers v31/v32, Stage 2 recovery behavior, and DNG-only intent.

## Integration constraints and next milestones

1. A persisted additional-cleanup toggle and sensitivity in the existing
   settings architecture, initially conservative and opt-in. Freeze settings
   with each capture (including durable journal recovery), rather than a
   process-global level that can change mid-shot. Off must preserve v0.3.4 output
   behaviour, including its existing HAL/quad correction. Do not change
   Camera2 request policy, lens selection, cropping, native Quad Bayer repair,
   or preview processing.
2. Single photo: use the actual stored CFA after ingress and reorder physical
   RGGB black levels by the stored CFA phase. Detect spatial candidates for
   JPEG in an app-owned copy. Only confirmed defects (validated HAL coordinates,
   calibrated/learned map) are eligible to modify the single DNG's RAW payload;
   do not save an unproven scene-point guess persistently. Preserve the
   baseline diagnostic “Save base DNG” behaviour. Ensure DNG thumbnails,
   compression, gain maps, XMP/as-shot crop and distortion remain consistent.
3. Multiframe: use GPU-safe private inputs, split/strip awareness, no duplicate
   correction or changes to shared ring/journal, and correct both reference
   and companions before the merge consumes them. If CPU alignment has consumed
   original samples, coordinate the same correction policy. Existing quad
   merging remains separate. For warm candidates, sample a bounded number of
   compatible RAW frames in sensor coordinates, reject mixed settings/origins
   and evaluate robustness under stationary scenes before learning.
4. Calibration/map identity: versioned device + physical/logical camera/route
   identity + readout/RAW format + resolved Bayer/Quad layout + stored size +
   crop/ISZ origin + remosaic/reduction state. The current persisted camera
   context omits several transient route fields; do not invent a map key from
   a replayed journal that lacks them. Calibration must validate dark coverage,
   exposure/ISO and levels, require repeated votes, and bound memory/storage.
   Imports must check schema, identity, sizes, coordinate ranges and integrity;
   writes should be atomic. No auto-promotion from tripod/timed runs or repeated
   views of the same static light. User controls: calibrate, clear, import, export.
5. Validate on X300 Ultra and X9 Ultra: 12.5 MP, 50 MP native/RAWR remosaic
   and HAL remosaic, Quad Merge on/off, full-size/ISZ variants, Rexture and
   HDR+ Quality, DNG-only/JPEG-only/DNG+JPEG, base DNG, crop and Ultra HDR,
   repeated capture; then add other device smoke tests. Measure memory,
   capture/write latency, hot/warm removal, retained fine detail and false
   positives against matched dark frames and real scenes.

## Stage 1 validation

Standalone native test is registered in `tests/CMakeLists.txt` and compiles as
C++17 (matching app native code). Reproduce without an Android SDK:

```sh
mkdir -p tmp/hot-pixel-host
g++ -std=c++17 -O2 -Wall -Wextra -Werror -pthread -Iapp/src/main/cpp \
  app/src/main/cpp/develop/BayerDefectCorrection.cpp \
  tests/native/bayer_defect_correction_test.cpp \
  -o tmp/hot-pixel-host/bayer_defect_correction_test
tmp/hot-pixel-host/bayer_defect_correction_test
# Optional synthetic 49.94 MP scan (about 100 MB RAW buffer):
tmp/hot-pixel-host/bayer_defect_correction_test --benchmark
```

Tests cover 10/12/14/16-bit levels, distinct black levels by phase, isolated
hot/dead, adjacent pairs, resolved bright detail, gradients, sensitivity,
disabled/invalid/non-Bayer inputs, capacity refusal, deterministic workers,
cluster repair, invalid coordinate rollback, edges and unchanged non-defects.
No mobile performance or real-image quality claims follow from synthetic tests.

Validation on the development host:
- C++17 warning-as-error build and all synthetic assertions: pass.
- AddressSanitizer + UndefinedBehaviorSanitizer: pass (LeakSanitizer was
  unavailable in this host sandbox; leak detection disabled for the rerun).
- 49.94 MP flat synthetic plane with 100 planted defects, four workers:
  all 100 detected; approximately 174 ms scan, 97 MiB peak process RSS
  including the full RAW buffer. This is host-specific, not phone evidence.
- Full Android/Gradle, Vulkan and device tests: pending. This workspace lacks
  the Android SDK and complete host CMake/Vulkan toolchain.

## Stage 4: explicit dark calibration and map management (validation build)

Image > Enhancement > Calibrate hot pixels opens the map manager. Select a
lens and a normal 4–8 frame ReTexture/HDR+ Quality burst before arming. Disable
torch/flash, native Quad Merge, bracket/ladder and RAW dump. Cover the lens
completely, let the capture ring fill with dark frames, arm, return to the
camera and press the shutter once within three minutes. Fixed high ISO and
shutter (e.g. ISO 9000, 1/8 s where supported) are useful for this dark test.
The normal photo is still saved. Off is sufficient for calibration; the
automatic correction setting remains independent.

The one-shot token is process-local, forwarded on the live capture request,
not written to the journal or DNG recipe. The spooler scans the original
durable journal, validates distributed per-phase darkness and levels, and
requires at least four and at least 75% independent votes among up to eight
frames. It uses one full RAW plane in CPU memory. It rejects bright/invalid
measurements, mixed metadata, flash, and unsupported routes without replacing
the previous map. There is no learning from normal captures or journal replay.
A covered-lens darkness test is a guard, not proof that every outlier is a
hardware defect. A valid zero-site result is distinct from a rejection.

For this first stage only **direct Bayer** (including HAL-remosaiced Bayer)
routes up to 56 MP qualify. App-remosaiced Quad, reduced/half and binned
fallbacks from a full-size route are deliberately unsupported until their
coordinate stability is measured. Persistent map keys include the frozen
profile/negotiated stream, camera IDs, exact photo dimensions/phase, geometry
and crop, mode, and level provenance. Changing a profile can invalidate the
match. Android-ID/firmware-derived device digest binds backups to the same
device, user, signing identity and firmware; no raw Android ID is stored.

The private versioned binary store supports at most 32 maps, 50,000 sites per
map and 8 MiB total. Exports/imports are explicit. Import replaces all maps
after confirmation and validates identity, format, bounds, duplicate keys and
checksum (accidental corruption detection, not a cryptographic signature).
Successful calibration replaces only its matching route, including valid
zero-site results. Clear removes all maps after confirmation. Writes use an
atomic rename of a synced temporary file. Failed validation preserves the old
store. Import and clear are unavailable while a calibration is armed/running;
cancel first. The diagnostic log is HOT_PIXEL_CALIBRATION, with result, frames,
votes and sites on success. Maps persist across app restart.

**No map is applied to JPEG or DNG in this stage.** Stage 2/3 automatic
correction remains unchanged. Stage 5 will validate matching and map
application, including the separate base-DNG decision. Host tests cover
persistent and transient synthetic sites, light leak, corrupt/foreign maps,
metadata gates, one-shot intent, round-trip and rejected overwrite. Android
build and device calibration remain to be verified.

The Oppo Find X9 Ultra recommended, native RAW and camera-remosaiced built-in
profiles now have zero merge-frame limit (app's configured cap); the root-only
200 MP F23/F70 routes remain capped at three. Stored custom profiles are not
overwritten; manually change a saved override if it still specifies three.

## Stage 5: safe application of saved calibration maps

The Stage 4 bundle schema and route-v1 identity are unchanged; existing maps
remain usable on the same device, app signing identity, firmware and exact
RAW route. Off bypasses automatic and calibrated correction. For Low, Medium
and High, the selected level controls scene-based automatic detection as
before. Matching saved sites are independently rechecked using the same High
hot/warm spatial test that measured them. A currently healthy mapped site is
not replaced. There is no minimum ISO gate and no normal-scene learning.

- Single JPEG/DNG: resolve the stored map from the actual post-ingress direct
  Bayer snapshot. After the unmodified snapshot has been durably journaled,
  repair only currently hot calibrated sites in the owned snapshot used by
  both outputs. JPEG still has its original HAL concealment and optional
  extra automatic scan on a separate private copy. Single DNG never uses
  unconfirmed automatic scene candidates. DNG-only jobs retain map intent.
- ReTexture and HDR+ Quality: resolve the same map against every frame's
  frozen RAW route and compatible metadata. Use the journal-private upload
  route even with two frames (where no automatic burst votes are attempted).
  On each full frame or even-aligned strip, recheck the mapped and voted
  sites against the original samples, union them, and repair once before
  merge/alignment/noise fitting. No extra full-resolution GPU image. The
  source journal, shared ring and calibration bundle remain unchanged.
- Save Base DNG: "Correct saved base DNG" is Off by default. When on, the
  original journal reference is read and only matching, currently hot
  calibration sites are repaired before any DNG edge crop. Never use
  burst-local votes to change the base. No map means no change. Off always
  retains the original base RAW payload.
- Scope remains direct Bayer/HAL-remosaiced routes up to 56 MP; no persistent
  map use on app-remosaiced Quad, reduced/half, mixed or incompatible routes,
  flash, native Quad Merge, bracket/ladder, RAW dumps, or other merge
  algorithms. Existing automatic correction behavior on eligible other
  stored-Bayer routes is retained. Explicit calibration measures the
  original journal, never newly corrected samples.

At request admission the native code loads an immutable, validated snapshot
of the device's maps. The actual RAW metadata resolves an exact route once.
Journal v33/v34 append only bounded, validated stored-frame coordinates and
the base-DNG policy; no device digest, route identity or calibration nonce
is persisted. Replay applies the frozen coordinates with a fresh spatial
recheck of the same original payload; it does not consult the current map
store. v31/v32 preserve automatic correction only, earlier jobs preserve
their legacy settings, and missing/damaged/foreign maps fail closed.

Logcat (RawrCamNative): HOT_PIXEL_MAP_MATCH (matched, sites, single/merge),
HOT_PIXEL_MAP_SINGLE (mapped, actual fixed/skipped), HOT_PIXEL_MAP_MERGE
(mapped, base intent), HOT_PIXEL_MERGE_FRAME (mappedRechecked plus total
fixed/skipped across both sources), HOT_PIXEL_MAP_BASE (mapped, fixed/skipped
only when base correction runs). Recheck counts are not hardware-defect
counts; mapped candidates can be healthy at a different exposure or sensor
temperature. An uncovered real scene may contain a genuine isolated bright
detail at a mapped coordinate: the current spatial recheck is conservative
but cannot guarantee zero false positives.

Device smoke: preserve the existing 817-site primary map; use the identical
12.5 MP route and a covered lens at the original calibration exposure.
Compare DNG-only single Off and enabled, ordinary six-frame merge with
base switch Off/On, then a well-lit control. Check logs and output integrity.
If no match, inspect capture route metadata rather than forcing a lens-name
match. User-facing calibration completion feedback and menu redesign are
deferred. No full Android build or physical sensor testing on the host.

## Stage 6: simplified shooting controls and lens-specific management

- Image settings show one **Hot pixel correction** switch (default Off).
  On uses the existing High automatic threshold and matching maps together;
  there are no new detection algorithms. Historical Low/Medium/High
  preferences all migrate to On (High). Old frozen journal sensitivity
  values and the device-bound v1 map format are unchanged.
- Matching map correction is used only when the global switch is On.
  Single DNGs remain map-only; normal Bayer merges combine automatic and
  calibrated rechecks; JPEG uses its private auto path. The existing
  opt-in saved-base DNG map correction remains separate.
- An existing, saved lens profile has a **Hot pixel calibration** entry.
  Calibrate/Recalibrate arms that lens and returns to the capture screen.
  The capture UI selects the requested lens if available; the native nonce
  also checks the actual captured lens before writing. A different lens
  is rejected; the old map is retained. Set up a compatible 4–8 frame
  ReTexture or HDR+ Quality burst before arming. No exposure, flash or
  multiframe settings are silently changed. Unsupported RAW routes and
  insufficient/bright frames still fail closed.
- The viewfinder shows armed and measuring text, then fades the success
  notice after three seconds or a plain-language rejection after five.
  A progress query is made only during an armed/pressed attempt, keyed to
  its nonce, without reopening the saved bundle on every query.
- The lens editor shows saved-map counts and dimensions for its lens name.
  This is an inventory, not a guarantee the current acquisition route
  matches: correction still requires the original complete fingerprint
  plus geometry and metadata. Renamed/changed profiles may need a new
  calibration. Clear calibration only removes maps bearing that lens ID.
  Lens map changes do not alter the profile JSON.
- Settings → Lenses → Sensor calibration maps manages all saved maps
  (including old profile names): export/import/clear all. Import replaces
  the bundle and remains device/firmware-bound. Failed calibration or
  wrong lens never overwrites any existing map.

Device acceptance: verify the pre-existing map count, On/Off with both
single and multiframe, automatic selection on return to the viewfinder,
successful/bright-frame/unsupported-route/wrong-lens attempts, notice
expiry, per-lens deletion and export/import. Confirm unrelated lens maps
survive an individual clear. No recalibration is necessary to migrate
existing maps. Host native tests cannot establish Android UI integration
or image quality.

### Stage 6 follow-up: measurement-only calibration

An armed calibration press never prepares public image targets, downloads a
film asset, publishes a gallery image, exports diagnostics/RAW dumps or
submits a normal merge. Insufficient frames, unsupported modes, expired arms
and rejected calibration frames do not fall back to a normal still. The
capture UI shows only the calibration notice, not a photo-save result.
The measurement samples the frozen RAW frames directly, from the existing
GPU readback adapter, CPU source, or uncommitted full-size acquisition journal.
No recoverable photo job is created: full-size acquisition temporary files
are discarded on release, not committed to the photo journal. The same
route checks, dark-frame measurement, device binding and atomic map store
remain in use. A completion marker releases ordinary camera/process leases
without going through the image output store. The next ordinary shutter
press retains its normal output settings.

Device acceptance: compare the gallery/file count before and after a covered
and uncovered calibration (including with DNG+JPEG, Save Base DNG and RAW
dump selected). A rejected single-frame mode should produce no file either.
Observe HOT_PIXEL_CALIBRATION_ONLY with outputs=none for submitted
measurements. Then take a normal photo to verify that its configured
outputs still save. Temporary acquisition files from process death are
handled by the existing abandoned-acquisition cleanup.


### v0.3.5 release: automatic six-sample calibration and eligibility

The earlier stage instructions above are historical. Calibration now requests
six RAW samples itself, with no dependence on the user's normal multiframe,
merge, or output settings. A route's existing safety limit can reduce that
request; fewer than four compatible samples rejects the calibration. A
calibration-only collection lease is released on success, rejection, or
camera reset, without changing the user's normal preferences.

The lens editor disables arming for a known non-Bayer, reduced/phase-fit,
over-56-MP, or fewer-than-four-frame photo route, and explains why. Old maps
remain manageable even if a lens is edited into an unsupported configuration.
The native preflight checks the actual negotiated camera context and target
lens before acquiring any frames. A configuration that passes preflight is
still subject to every per-frame compatibility and darkness check.

No capture changes are made to the existing automatic JPEG and burst
correction, native Quad Merge, or map fingerprint/storage format.

# RAWR Frame Rexture quality controls

Settings > Multiframe > Rexture Quality (visible only with Rexture selected):

| Control | Default | Optional |
| --- | --- | --- |
| Alignment search | 81 candidates | 9 candidates |
| Alignment pyramid precision | FP32 | FP16 |
| Additional motion check | On | Off |

These settings are independent, saved in preferences and in the shutter-time
capture recipe and multiframe journal. Older journals use the defaults.
They affect only Rexture. The controls are disabled when Multiframe is off,
and the motion-check control is disabled while Rexturation is off (its saved
value is preserved). The alignment controls affect GPU-aligned
companions: existing CPU-supplied flow and the exposure ladder's separate
short-frame alignment remain unchanged. The additional motion check is the
per-companion Rexturation (detail-fit) weight, not Rexture's general motion
robustness; it has no effect when Rexturation itself is disabled.

The 81-candidate option preserves the Frame 0.3.5 half-resolution 9x9 block
search, including its prior guard for repeating textures. The 9-candidate
option searches 3x3 at that level, using squared differences and edge clamping.
The other levels and the Lucas–Kanade refinement radius are unchanged. FP16
changes the alignment pyramid storage only; both precisions retain the original
software sampling and FP32 arithmetic. This is not the entire upstream #257
fast path. Diagnostic reference observers retain full precision/wide search.

When the detail-fit motion check is off its two per-slot weights are neutral
1x1 images initialized to one, and the per-companion motion-test dispatch is
skipped. The remaining fit and general motion robustness math is unchanged.
When it is on the original full-size weight and dispatch are used.

Frame v0.3.6 uses its own CPU full-burst temporal detector and retains
per-lens calibration; the #257 GPU burst detector, journal sum helper and
detector-specific scheduling are not adopted. Existing pre-#257
sensor/metadata correction paths remain unchanged. See
[temporal correction validation](hot-pixel-temporal-validation.md). To preserve the old
production math, #257's sampled interpolation/accumulation, new LK kernels,
and related coordinator/scheduling changes are not adopted. Its independent
Debug pipeline -O2 optimization is retained, as are the other 13 integrated
upstream commits (including the later JPEG prewarm).

The original precision is also used for the conservative camera-open memory
budget (the optional modes may allocate less). A change of pyramid precision
or fit-motion setting invalidates the cached arena before the next merge.

Verification before device testing: host shaderc compilation and byte equality
of the modified default shader variants against Frame 0.3.5, layout checks
and backward-compatible journal round trips. This does not claim bit-identical
full DNGs or device execution on every camera or Vulkan driver.

# RAWR Frame MFSR Stage 20

A phone benchmark of the real Freeze reconstruction and a set of changes which reduce its GPU memory traffic.
**No phone has run it yet.** Every result below is from a Linux container with Mesa llvmpipe (a software GL
renderer) or from an Android build. Nothing here says anything about phone speed, memory or thermals.

## Changes

Each variant is one flag against the control, which keeps the Stage 19 behaviour and remains the default.

| Flag | Variant | Change | Output against control |
| ---: | --- | --- | --- |
| 1 | `reuse_buffers` | Allocate the four buffers once, update in place | identical |
| 2 | `cfa_output` | Write and read back one value per CFA site, not RGB and support | identical |
| 4 | `compact_tap` | FP32 intermediates, 64 bytes per pixel and frame instead of 80 | identical |
| 16 | `async_readback` | Up to three tiles in flight behind fences | identical |
| 32 | `small_tiles` | 64×32 tiles | identical |
| 8 | `mixed_tap` | FP32 guide, FP16 wide, sum and mass: 48 bytes | close, not identical |

`compact_tap` drops the source position, which the second pass recomputes, and keeps the per-frame vote in a private
array. `exact_combined` is 2+4+16, `exact_small` adds 32, `mixed_combined` is 2+8+16.

`FrameSr::Request` gained `glesVariant` and optional timing output; `Result` reports time per phase. The shader has
one copy of the reconstruction maths for all layouts.

### Sizes, from the buffer layout (not measured traffic)

| At 12,468,480 output pixels | Control | Variant |
| --- | ---: | ---: |
| Intermediate writes, 30 frames | 29.9 GB | 23.9 GB compact, 18.0 GB mixed |
| Readback and private candidate | 190 MiB | 48 MiB with `cfa_output` |
| Intermediate buffer per tile, 30 frames | 18.75 MiB | 4.7 MiB with small tiles |

## Rejected

FP16 for all four intermediate vectors (32 bytes) failed. Against the CPU on the small fixtures, support deviated by
up to 0.07 where the gate is 0.002, and the peak RGB error reached about 7 codes at 12 bits. Rounding the guide
changes which frames the motion test accepts. `mixed_tap` keeps the guide in FP32 and passes.

## Results

- Parity on 90×70 bursts (4, 12, 30, 32 frames; 1×, 1.5×, 2×; several CFA orders, local offsets, a moving patch, a
  rejected frame): control RGB RMS at most 1.4e-7. Every exact variant matches the control bit for bit. `mixed_tap`
  has RMS 1.9e-5, peak 4.8e-4 and the same support as control.
- Full 12-frame 2× synthetic journal, 4080×3056: variants 1, 2, 4, 16 and 22 produce a DNG byte-identical to the
  Stage 19 GLES file. `mixed_combined` (26) differs from the CPU file at 3,932 of 12,468,480 sites and from the GLES
  control at 2,897, never by more than one code (RMS 0.018).
- Failure cases for every variant: cancel before start, invalid mesh, empty support and a missing noise profile
  publish nothing and the next call works. Cancel during a render returns without partial output (control and
  `exact_combined`).
- The benchmark's quick preset passes on the host, with registration on 1024×768 synthetic bursts (all 12 and all 30
  frames aligned).
- The full preset passes on the host: 12, 24 and 30 frames at 2× and 1.5× through the whole adapter.
  `exact_combined` gives the same output codes as control, `mixed_combined` differs by at most one code, and at
  12 frames 2× the GPU control and the CPU also differ by at most one code. The first run exposed a benchmark fixture
  fault: its shifts left too little phase coverage for 2× at 12 frames. After the fix, that block and the quick preset
  were run again; the 24 and 30 frame and 1.5× cases were not.
- Android: the benchmark APK builds (SDK 36, NDK 29.0.14206865). The app's debug APK builds, and its native library
  also builds with `RAWR_FRAME_SR_PROTOTYPE` and `RAWR_FRAME_SR_GLES` on. This is the first Android compile of the
  adapter and kernel. Neither APK has run on a device.

## Departures from the plan

- The benchmark is a standalone project in `gpu-tests/freeze`, not a test inside the `gpu-tests` module, because
  that module's build first needs a release native build of the whole app. It has buttons as well as an
  instrumentation test, so `adb` is optional.
- The device report has stage times and peak RSS. It has no GPU timer queries and no measured memory traffic.

## Still open

- Phone measurements, and with them the choice of variant and of GLES against Vulkan.
- Seams and quality on real bursts: text, motion, highlights. Tile-size variants agree bit for bit on synthetic
  content only.
- Everything under integration in [docs/mfsr.md](../../../docs/mfsr.md).

## Reproduce

```sh
bash native/multiframe/merge_mfsr/run_freeze.sh
bash tools/frame_sr/build_bench.sh
EGL_PLATFORM=surfaceless tmp/bench/bench --samples 1
```

The full DNG comparison is in [STAGE19.md](STAGE19.md), without the `git apply` lines; set
`FRAME_SR_GLES_VARIANT` for a variant. Phone procedure: [gpu-tests/freeze](../../../gpu-tests/freeze/README.md).

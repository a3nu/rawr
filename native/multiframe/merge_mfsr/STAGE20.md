# RAWR Frame MFSR Stage 20

A phone benchmark of the real Freeze reconstruction and a set of changes which reduce its GPU memory traffic.
Phone results are in [their own section](#phone-results). The results before it are from a Linux container with
Mesa llvmpipe (a software GL renderer) or from an Android build, and say nothing about phones.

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
  adapter and kernel.

## Phone results

The owner ran the quick and then the full preset, unplugged, on an Oppo CPH2841 and a Vivo V2562 (both SM8850,
Adreno 840, Android 17, drivers V@0842.56.1 and V@0842.44.1). All four runs passed every correctness check. Thermal
status stayed 0 and battery temperature went from about 32 to 37 °C. The camera app was not involved.

The fixtures are synthetic. In the full preset only 12 frames 2× has four samples; every other block has one, so
read differences under about 20% as noise.

### Exact variant against control, full size

`exact_combined` (22) gave the same output codes as control in every block on both phones.

| Frames, scale | Oppo GPU s | Vivo GPU s | Oppo align s | Vivo align s | Oppo total s | Vivo total s |
| --- | --- | --- | ---: | ---: | ---: | ---: |
| 12, 2× | 5.6 → 2.2 | 8.7 → 3.1 | 3.5 to 4.3 | 1.9 | 6.6 | 5.1 |
| 12, 1.5× | 6.0 → 2.2 | 11.8 → 3.6 | 7.3 | 3.7 | 9.7 | 7.4 |
| 24, 2× | 7.2 → 4.3 | 10.4 → 7.0 | 6.1 | 4.5 | 10.6 | 11.6 |
| 24, 1.5× | 8.4 → 4.4 | 13.5 → 7.1 | 11.4 | 7.7 | 16.0 | 15.0 |
| 30, 2× | 9.0 → 5.4 | 14.0 → 8.8 | 11.1 | 5.6 | 16.7 | 14.6 |
| 30, 1.5× | 11.4 → 5.5 | 15.0 → 8.9 | 13.3 | 9.7 | 19.1 | 18.9 |

Totals are for the adapter call with `exact_combined`; they exclude capture and DNG writing.

### What the numbers show

- The speed comes from `async_readback`. Alone it took the 12-frame region from 1.3 s to 0.61 s (Oppo) and from
  2.5 s to 0.87 s (Vivo). The traffic reductions alone (flags 1, 2, 4, 8) were no faster than control there. The
  likely reason is that the GPU no longer idles between tiles and clocks down; clocks were not measured.
- On top of it, `cfa_output` and `compact_tap` save up to about 17% on the 30-frame region and cut readback from
  190 to 48 MiB at full size.
- `mixed_combined` is within 3% of `exact_combined` and changes about 0.04% of sites by one code. No reason to use
  it.
- `small_tiles` alone is about three times slower than control, and `exact_small` saves only a few MiB.
- GPU and CPU differ at 70,385 of 12,468,480 sites on both phones, never by more than one code. That is RMS 0.075,
  inside the 0.1 gate but much closer to it than llvmpipe (4,310 sites).
- The CPU reference took 67 s (Oppo) and 48 s (Vivo) at 12 frames 2×. It is no fallback for the app.
- Peak process RSS with `exact_combined` was 0.77 to 0.89 GiB at 12 frames and 1.7 to 1.8 GiB at 30 frames 1.5×.
  GPU buffers peak at about 22 MiB, so most of it is CPU frames and planes.
- Alignment is now the largest or second largest cost. It runs on one thread, one frame after another. The Oppo was
  usually slower at it than the Vivo and varied by up to 2× between runs.
- Cancellation returned in 3 to 13 ms.

Recommendation: use `exact_combined` when MFSR is wired into the app. The next saving is in alignment: its frames
are independent, so they can run on several threads with the same output. Not done or measured yet.

## Departures from the plan

- The benchmark is a standalone project in `gpu-tests/freeze`, not a test inside the `gpu-tests` module, because
  that module's build first needs a release native build of the whole app. It has buttons as well as an
  instrumentation test, so `adb` is optional.
- The device report has stage times and peak RSS. It has no GPU timer queries and no measured memory traffic.

## Still open

- GLES against Vulkan. The GLES times above are usable for a first integration.
- Repeated shots and a warm phone: each block ran once or four times with thermal status 0.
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

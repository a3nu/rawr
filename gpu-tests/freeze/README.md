# Freeze benchmark APK

Times the experimental MFSR reconstruction kernel on a phone and checks its output against the CPU reference.
It uses synthetic frames only: no camera, no photos, no permissions. It installs beside RAWR Frame as
**Freeze bench** and does not touch it.

It is a standalone Gradle project, separate from `gpu-tests`, so that it does not need a native build of the app.

## Run it on the phone

1. Install `freeze-bench-debug.apk` (copy it to the phone and open it, or `adb install -r`).
2. Unplug the phone and let it cool for a few minutes.
3. Open **Freeze bench**, tap **Quick run**, and keep the screen on until it prints `RESULT:`.
4. Cool down again, then tap **Full run**. It takes much longer. **Cancel** stops between tiles and merges.
5. Each run saves one text file to `Downloads/freeze-bench-*.txt`. Send both files back.

If the app closes during a run, open it again and run **Quick run** once more, then say which run closed. A killed
process leaves no Downloads file, but `adb logcat -d -s RawrFreeze` still has the records.

## What a run does

| Stage | Preset | Contents |
| --- | --- | --- |
| Parity | both | Every variant against the CPU on small bursts, and the cases which must decline without output |
| Region | both | Registration, then 1024×768 to 2048×1536 with 12 and 30 frames, every variant, plus mid-run cancel |
| Full | full | The whole adapter on a 4080×3060 RAW16 burst: 12, 24 and 30 frames, 2× and 1.5×, three variants |
| CPU | full | One CPU merge at 12 frames 2×, compared code by code with the GPU output |

A case is skipped, and says so, when there is not enough free memory. A `software` renderer is labelled as such and
its timings mean nothing for a phone.

Variants are flags from `native/multiframe/merge_mfsr/Freeze.h`. `control` is the Stage 19 behaviour.

## Reading the output

- `RESULT: all correctness checks passed` covers parity, failure cases and cancellation, not photographic quality.
- `dControl` is the largest difference from the control output. It must be 0 for every variant except `mixed_tap`
  and `mixed_combined`.
- `wait` is time blocked on the GPU. With tiles in flight (`async_readback` and the combinations) compare totals,
  not single phases.
- `tap_bytes_logical` is arithmetic from the buffer layout. It is not measured memory traffic.
- `peakRSS` is the peak of this test process, not of a camera capture.

## Build it

From the repository root, with `ANDROID_HOME` set (SDK 36, NDK 29.0.14206865, CMake 3.31.6, JDK 17):

```sh
./gradlew -p gpu-tests/freeze assembleDebug
```

The APK is `gpu-tests/freeze/build/outputs/apk/debug/freeze-bench-debug.apk`.

Scripted form, if `adb` is at hand:

```sh
./gradlew -p gpu-tests/freeze assembleDebug assembleDebugAndroidTest
adb install -r gpu-tests/freeze/build/outputs/apk/debug/freeze-bench-debug.apk
adb install -r gpu-tests/freeze/build/outputs/apk/androidTest/debug/freeze-bench-debug-androidTest.apk
adb shell am instrument -w -r -e preset quick com.rawr.freezebench.test/androidx.test.runner.AndroidJUnitRunner
adb exec-out run-as com.rawr.freezebench cat files/freeze-results/quick.txt
```

The same benchmark core builds on Linux, for correctness only:

```sh
bash tools/frame_sr/build_bench.sh
EGL_PLATFORM=surfaceless tmp/bench/bench --samples 1
```

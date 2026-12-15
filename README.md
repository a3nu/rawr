<p align="center">
  <img src="docs/assets/rawr-frame-logo.svg" alt="RAWR Frame logo" width="160">
</p>

# RAWR Frame

An independent, photography-focused fork of [RAWR](https://github.com/adityawarmanfw/rawr),
with rangefinder-inspired composition and full-resolution RAW capture. The full viewfinder
remains visible, with framelines marking the intended photograph instead of digital zoom.
Requires RAW camera access and compatible Vulkan hardware.

## Project direction

RAWR Frame has diverged from upstream's photo aspect-ratio implementation. It maintains
its own unified aspect-ratio, focal-length crop and frameline engine, while selectively
integrating upstream imaging, processing, performance, compatibility and stability improvements.
The imaging baseline for v0.3.0 is upstream [22cbde26](https://github.com/adityawarmanfw/rawr/commit/22cbde26811045c5001f379c4889e93fe59d6142),
including Quad Merge and its dotted-edge fix.

This fork focuses on still photography only. Upstream video code and changes are retained
when integrated, but video recording and related workflows are not tested or actively supported
by RAWR Frame. For video use, prefer the original RAWR project.

## Composition features

- Native sensor aspect plus zero to three global, reorderable aspect-ratio presets;
  standard ratios, XPan (65:24), and custom width:height. Defaults: 3:2, 1:1 and 16:9.
- Up to three configurable crop presets per lens, with custom labels and multipliers
  from 1.05× to 2.00× in 0.01× increments. Aspect and focal-length crop are independent
  and combine into one composition window.
- Full-sensor viewfinder with global frameline styles (solid, dotted, dashed, corners,
  classic, ticks, hybrid or none), six colours, three thicknesses, and outside dimming
  from 0% to 100% in 5% increments (minimum 15% when framelines are hidden).
- Full-frame or crop-aligned grid, optional per-lens composition memory, and persistent
  global aspect selection. Full settings backup/import includes the aspect presets,
  their ordering and custom values.
- Reversible DNG composition through `DefaultUserCrop` and Camera Raw XMP metadata,
  retaining the available RAW pixels and physical focal length metadata.
- Optional physical JPEG crop with matching Ultra HDR gain map. Stride-aware encoding
  avoids allocating an additional full-sized cropped image buffer.
- Separate application identity and launcher icon; install alongside official RAWR builds.

## How to use

1. In **Settings → Display & Controls → Aspect ratio**, add, edit, remove or reorder up to
   three aspect presets. Tap the aspect button beside the shutter to cycle through Native
   and the configured presets.
2. Long-press a lens button, enable **Composition crop**, and configure its crop presets
   and labels. Double-tap the active lens to cycle through native 1× and its presets.
3. In **Display & Controls**, adjust framelines, grid alignment and optional per-lens
   composition memory. The selected global aspect persists across lens changes and relaunches.
4. In **JPEG** settings, use **Crop JPEG to framelines** (on by default) to control JPEG cropping.

| Photo output | JPEG cropping on | JPEG cropping off |
| --- | --- | --- |
| DNG only | Reversible DNG crop | Reversible DNG crop |
| JPEG only | Cropped JPEG | Full-frame JPEG; composition framelines inactive |
| JPEG + DNG | Cropped JPEG and reversible DNG crop | Full-frame JPEG and reversible DNG crop |

Native aspect at 1× adds no composition crop. Existing technical sensor and merge crops still apply.

## Compatibility and limitations

- Tested on Vivo X300 Ultra, including 50 MP capture across its three physical lenses,
  combined framing, preset management, and settings backup/import. Other devices and modes
  are not comprehensively device-tested.
- DNG cropping depends on editor support. Lightroom supports reversible crops; some Android
  galleries may show the full RAW image. Exact framing depends on preview and capture geometry.
- No embedded JPEG preview is added to DNGs. Use JPEG + DNG with JPEG cropping enabled
  for cropped gallery images while retaining RAW data.
- Ultra HDR gain-map geometry is tested; comprehensive HDR playback, broader device testing
  and video validation remain outside the current test coverage.

Download available APKs from [GitHub Releases](https://github.com/a3nu/rawr/releases).
Updates require the same signing identity. RAWR Frame's separate app ID leaves official RAWR unaffected.

RAWR Frame is developed with AI assistance. Credit for the original camera engine,
processing pipeline and application architecture belongs to the RAWR developer and contributors.

## Build

Use JDK 17, an Android SDK, and `uv` on macOS or Linux. Install the pinned components:

```sh
sdkmanager 'platforms;android-36' 'build-tools;36.0.0' 'ndk;29.0.14206865' 'cmake;3.31.6'
export ANDROID_HOME=/path/to/android-sdk
./gradlew :app:assembleDebug
```

Debug APK: `app/build/outputs/apk/debug/app-debug.apk`.
Install explicitly with `adb install -r <apk>`. The debug application ID is
`com.rawr.camera.framelines.debug` (RAWR Frame Dev); release uses `com.rawr.camera.framelines` (RAWR Frame).

See [build and signing](docs/build.md), [native architecture](app/src/main/cpp/ARCHITECTURE.md),
and [native modules](native/README.md).

## Checks

```sh
./gradlew :app:testDebugUnitTest :app:testReleaseUnitTest :app:lintDebug :app:lintRelease
cmake -S tests -B tmp/host-tests -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build tmp/host-tests --parallel 4
ctest --test-dir tmp/host-tests --output-on-failure
uv run --no-project tools/release/repository_hygiene.py
```

See [host tests](tests/README.md) for dependencies and sanitizers, and
[offline replay](docs/replay.md) for the retained MoltenVK tools and limitations.


## License

See [LICENSE](LICENSE), [NOTICE](NOTICE), and [third-party notices](THIRD_PARTY_NOTICES.md).

<p align="center">
  <img src="docs/assets/rawr-logo.png" alt="Rawr logo" width="200">
</p>

# Rawr

An Android RAW based camera application with GPU image processing, film simulation, JPEG/DNG
capture, video recording, and DNG renderer.

Requires RAW camera access and compatible Vulkan hardware. General device compatibility is not yet established.

## RAWR Frame

RAWR Frame is an independent, experimental fork of [RAWR](https://github.com/adityawarmanfw/rawr)
focused on rangefinder-inspired composition. Instead of digitally magnifying the live view,
it retains the full viewfinder image and displays framelines around the intended composition,
allowing photographers to see beyond the frame.

### Composition features

- Up to three configurable crop presets per physical lens, with custom labels and multipliers
  from 1.10× to 2.00× in 0.01× increments. Presets can be enabled per lens and reordered.
- Double-tap the active lens to cycle through its native composition and enabled crop presets.
  Single-tap lens selection and long-press lens settings remain available.
- Global frameline appearance: solid, dotted, dashed, corners, classic, ticks, hybrid or none;
  white, black, yellow, green, red or blue; three thicknesses; and outside dimming from 0% to 100%
  in 5% increments (minimum 15% when framelines are hidden).
- Full-frame or crop-aligned grid and optional per-lens
  composition memory across app launches.
- Reversible DNG cropping via `DefaultUserCrop` and Adobe Camera Raw XMP crop metadata,
  retaining the original RAW pixel data and physical focal length metadata.
- Optional physical JPEG cropping before encoding, including matching Ultra HDR gain-map crops.
- Resolution-independent crop geometry, designed for both binned and high-resolution captures
  without an additional full-sized cropped image buffer.
- Separate app identity and launcher icon, allowing installation alongside official RAWR builds.

### How to use

1. Open a lens profile (long-press its lens button), enable **Composition crop**, and configure
   the desired crop presets and labels.
2. In Photo mode, double-tap the active lens button to cycle through the configured compositions
   and return to the native frame. The live view stays full-frame.
3. In **Display & Controls**, configure frameline appearance, grid alignment and the optional
   **Remember crop presets on relaunch** setting (off by default).
4. In **JPEG** settings, use **Crop JPEG to framelines** (on by default) to control whether
   saved JPEGs follow the selected composition.

| Photo output | JPEG cropping on | JPEG cropping off |
| --- | --- | --- |
| DNG only | Reversible DNG crop | Reversible DNG crop |
| JPEG only | Cropped JPEG | Full-frame JPEG; composition framelines inactive |
| JPEG + DNG | Cropped JPEG and reversible DNG crop | Full-frame JPEG and reversible DNG crop |

Native 1× captures remain uncropped. Video recording is unchanged by the composition feature.

### Compatibility and limitations

- Device testing has been performed on the Vivo X300 Ultra, including 50 MP captures across
  all three physical lenses. Other devices and sensor modes have not been comprehensively
  device-tested. Crop geometry is resolution-independent; exact framing can still depend on
  the camera's preview and capture geometry.
- DNG crops depend on the RAW editor honouring the metadata. Lightroom has been tested for
  reversible crops. Some Android galleries show the full RAW image instead.
- RAWR Frame does not add embedded JPEG previews to DNGs. Use JPEG + DNG with JPEG cropping
  enabled if you want cropped images in the gallery while retaining the full RAW data.
- Ultra HDR gain-map crop geometry has been tested; comprehensive HDR playback, DNG conversion
  round trips and broader device regression testing are still outstanding.

Preview APKs, when available, can be found in this fork's GitHub Releases. Use the same signing
identity for updates; installing an APK signed with a different key may require uninstalling
an existing copy of the fork. The original RAWR application is unaffected by the separate app ID.

RAWR Frame is developed with AI assistance and aims to keep composition changes isolated from
RAWR's existing camera and image-processing architecture, minimizing the maintenance burden
and making eventual upstream adoption easier. Credit for the original camera engine, processing
pipeline and application architecture belongs to the RAWR developer and contributors.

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

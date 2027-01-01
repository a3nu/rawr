<p align="center">
  <img src="docs/assets/rawr-frame-logo.svg" alt="RAWR Frame logo" width="160">
</p>

# RAWR Frame

An independent, photography-focused fork of [RAWR](https://github.com/adityawarmanfw/rawr),
with rangefinder-inspired composition, a hybrid OVF/EVF viewfinder, and full-resolution
RAW capture. Compose using full-frame framelines or a magnified preview of the intended
photograph, without sacrificing the available RAW pixels.
Requires RAW camera access and compatible Vulkan hardware.

## Project direction

RAWR Frame has diverged from upstream's photo aspect-ratio implementation. It maintains
its own unified aspect-ratio, focal-length crop and frameline engine, while selectively
integrating upstream imaging, processing, performance, compatibility and stability improvements.
Which upstream changes are included is recorded in [upstream integration](docs/upstream.md).

This fork focuses on still photography only. Upstream video code and changes are retained
when integrated, but video recording and related workflows are not tested or actively supported
by RAWR Frame. For video use, prefer the original RAWR project.

## Changes

See the [changelog](CHANGELOG.md) for what changed in each version.

## Automatic hot pixel correction

Optional for single-frame JPEGs and compatible Bayer Rexture/HDR+ Quality merges, including merged DNG
output, with per-lens sensor calibration. Automatic detection is an estimate: an unresolved stationary point
of light may resemble a sensor defect. Native Quad/4×4, reduced RAW and incompatible sensor routes do not
support persistent calibration. See [hot pixel correction](docs/hot-pixel-temporal-validation.md) and
[Rexture quality controls](docs/rexture-quality-controls.md).

## Multiframe super resolution (experimental)

**Multiframe → Merge Algorithm → MFSR** combines the small hand movements within a burst into real detail, without
AI. The photo keeps the lens's whole view: 1× gives a cleaner, sharper 12.5 MP photo, 1.5× about 28 MP and 2× about
50 MP. It runs on in-sensor zoom lenses and on lenses with no 48/50 MP output. The merged DNG holds all three colours
for every pixel. Keep subjects still. See [MFSR](docs/mfsr.md).

## Oppo Find X9 Ultra

- Calibrated 14mm ultrawide distortion correction for both 12.5 MP and 50 MP
  captures, applied to the viewfinder, JPEG and DNG.
- New default Recommended RAW device profile:
  RAWR remosaicing for H0.6, H1x and H3x, with camera HAL remosaicing for H10x.
- Native RAW, remosaiced RAW and the existing root-dependent 200 MP profiles
  remain available with the updated ultrawide correction.
- All four profiles support model identifiers CPH2841, PMA110 and PMA120.
  Device testing was performed on CPH2841.

## Composition features

- Native sensor aspect plus zero to three global aspect-ratio presets;
  standard ratios, XPan (65:24), and custom width:height. Defaults: 3:2, 1:1 and 16:9.
- Up to three configurable crop presets per lens, with custom labels and unique multipliers
  from 1.05× to 2.00× in 0.01× increments. Aspect and focal-length crop are independent
  and combine into one composition window.
- Both preset lists support drag-to-reorder, individual enable/disable, editing and deletion.
  Only enabled presets participate in capture cycling. Native framing remains always available.
- Hybrid composition viewfinder: OVF provides a full-frame, rangefinder-style view
  with framelines; EVF displays the intended composition using software preview cropping.
  Both support native framing, aspect-only, crop-only and combined compositions.
  Switching modes preserves the underlying AF/AE targets and capture geometry.
- OVF with global frameline styles (solid, dotted, dashed, corners,
  classic, ticks, hybrid or none), six colours, three thicknesses, and outside dimming
  from 0% to 100% in 5% increments (minimum 15% when framelines are hidden).
- Full-frame or crop-aligned grid, optional per-lens composition memory, and persistent
  global aspect selection. Settings backup/import preserves preset ordering,
  individual enabled states and custom values.
- Reversible DNG composition through `DefaultUserCrop` and Camera Raw XMP metadata,
  retaining the available RAW pixels and physical focal length metadata.
- Optional physical JPEG crop with matching Ultra HDR gain map. Stride-aware encoding
  avoids allocating an additional full-sized cropped image buffer.
- Separate application identity and launcher icon; install alongside official RAWR builds.

## Capture controls

- Configurable Fn1 and Fn2 shortcuts beside the shutter button, assignable to Multi,
  Aspect Ratio, Level, Film, Brightness Boost, Viewfinder Mode, Memory Recall or None.
- Long-press shortcuts to navigate directly to their relevant settings.
- Two electronic level styles: the original RAWR level and a compact Horizon level
  with independent roll and pitch alignment indicators.
- The Level shortcut cycles between Off, Original and Horizon.
- The Viewfinder Mode shortcut switches between OVF and EVF. The selected mode
  persists across relaunches, and frameline preferences remain editable in EVF.
- Screen Brightness Boost provides a configurable 75–100% window brightness override
  in 5% increments, defaulting to 85% and disabled initially. The last activation
  state can optionally be remembered across relaunches. System brightness is
  restored when leaving the capture screen.
- Exposure step in **Settings → Display & Control → Exposure controls**:
  Default (original fine adjustment), 1/3 stop, 1/2 stop or 1 stop.
  Standard detents use conventional ISO and shutter values within each lens's
  legal range; EV compensation and video shutter angles retain their original controls.
  Existing exposure values, automatic exposure, the AE slowest-shutter setting and MEM
  values are not rounded when you change the preference. An off-grid manual value
  moves to the next detent in the direction of the adjustment.
- Double-tap composition cycling works with both individual and grouped lenses.

## Memory Recall (MEM)

- Assign MEM to Fn1 or Fn2 in Display & Control.
- Tap to cycle through saved memory slots and OFF.
- Long-press to save, overwrite, rename or delete memory slots.
- Supports up to five slots with custom names of up to eight characters.
- Recalls the selected Rextone library look when the experimental engine is on;
  unsaved look adjustments are retained in the slot, and MEM OFF restores the
  look used before recall. Existing legacy slots remain compatible. If a look
  requires the other rendering engine, MEM restores the supported camera
  settings and reports the mismatch without switching engines automatically.
- Composition, multiframe and exposure-step preferences are independent of MEM.
  Changing physical lenses may reset exposure settings; recalling a slot does
  not continuously enforce its saved values.

## How to use

1. In **Settings → Display & Control → Aspect ratio**, configure up to three aspect presets.
   Drag to reorder, uncheck to temporarily disable, or tap a preset to edit it.
   Tap the Aspect Ratio shortcut to cycle through Native and enabled presets.
2. Long-press a lens button, enable **Composition crop**, and configure its crop presets
   and labels. Double-tap the active lens to cycle through native 1× and enabled presets.
   On grouped lenses, a single tap on the active lens opens its variants.
3. In **Display & Control**, configure Fn1/Fn2 shortcuts, electronic level style,
   framelines, grid alignment and optional per-lens composition memory.
   The selected global aspect persists across lens changes and relaunches.
4. Long-press a shortcut to open its relevant settings. Assigning a function already
   placed elsewhere in the capture layout swaps the two controls.
5. In **Display & Control**, select OVF or EVF and configure Screen Brightness Boost.
   Assign either function to an Fn shortcut for quick access. EVF follows the active
   aspect ratio and crop preset without changing RAW acquisition.
6. In **JPEG** settings, use **Crop JPEG to framelines** (on by default) to control JPEG cropping.
7. In **Display & Control → Exposure controls → Exposure step**, choose the manual
   ISO and shutter adjustment increments. Default preserves the original behaviour;
   the slowest shutter in Auto Exposure and recalled MEM values remain independent.

| Photo output | JPEG cropping on | JPEG cropping off |
| --- | --- | --- |
| DNG only | Reversible DNG crop | Reversible DNG crop |
| JPEG only | Cropped JPEG | Full-frame JPEG; composition preview inactive |
| JPEG + DNG | Cropped JPEG and reversible DNG crop | Full-frame JPEG and reversible DNG crop |

Native aspect at 1× adds no composition crop. Existing technical sensor and merge crops still apply.

## Compatibility and limitations

- Tested on Vivo X300 Ultra, including 50 MP capture across its three physical lenses,
  combined framing, preset management, settings backup/import, brightness boost,
  OVF/EVF switching and AF/AE target translation. Other devices and modes
  are not comprehensively device-tested.
- OVF is a simulated rangefinder-style view, not a physical optical viewfinder.
  EVF changes presentation only; it does not introduce sensor-level digital zoom.
- Histogram, waveform and automatic exposure retain their existing source-image
  sampling behaviour, which may include areas outside the EVF composition.
- Brightness Boost does not guarantee activation of device-specific outdoor
  High Brightness Mode (HBM).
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
and [native modules](native/README.md). Contributors and coding agents start with [AGENTS.md](AGENTS.md).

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

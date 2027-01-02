# Stage 27: movement, blown highlights, out-of-focus areas, and the three motion modes

2 January 2027. Answers the owner's fifth phone test (Stage 26 build) and adds Blur and Remove. **Nothing here has run
on a phone.** Every number is from simulated scenes.

## What the phone showed, and why

| Seen | Cause |
| --- | --- |
| Foliage that looks double or smeared | The colour map and the kernel each judged movement, both too loosely. Moving places came out worse than from one frame (2.46 against 1.85 % error) |
| Specks and coloured edges on bright twigs | After white balance each colour clips at another level; and the false-colour guard took a bright twig for texture and greyed the leaves beside it |
| Blocky out-of-focus foliage | The photosites under one lens of a quad sensor look past each other out of focus |
| 20x: serrated edges, already in the base DNG | The same shift (simulated base conversion below); each photosite is also small and noisy |

## What changed

- **One movement map per frame** (`Steady`, cells of 4 photosites), used by the colour map and the kernel. The
  difference to the reference is compared with what a small displacement and the noise explain, so dark places count as
  much as bright ones. Where something moved, `track()` first looks for where it went (up to 10 photosites).
  The mesh is finer for that: a node every 16 photosites.
- **Motion modes.** Freeze: the reference decides. Remove (`reveal()`): per cell the middle of all frames decides, so
  what most frames show stays. Blur: the detail of Remove plus the plain average for what moved. All are decided cell by
  cell. With fewer than three usable frames both become Freeze.
- **`Shoulder`**: around places where samples are clipped, every colour reaches white together during the merge. Undone
  in the result. Bright places that are not clipped are untouched (they lost sharpness when it applied everywhere).
- **`Halves`**: how far the photosites of a block look from where they lie, measured from the two halves of the
  reference, in both directions together as the blur is round. The kernel and the colour map then use each sample where
  it looks. No lens profile has to say so. Nothing was found on any sharp simulated scene.
- **GPU**: the same in all modes (`freeze_test`, CPU against GPU below 1e-6 RMS, half-float variant 3e-5). Each tile gets only its
  part of the meshes. Before, every tile carried every frame's whole mesh, about 1.1 MB, 7 GB for a 50 MP photo.
- A frame that had not moved at all read one value past the guide's last pixel. Fixed in `Plane::sample`.

Error in percent of white, brightness / colour, 2x, 12 quad frames, Stage 26 to now.

| Scene | Stage 26 | Now |
| --- | --- | --- |
| Foliage, strong wind | 2.46 / 3.25 | 1.21 / 2.34 |
| Foliage, light wind | 1.07 / 2.24 | 0.84 / 2.10 |
| Out of focus, halves one photosite off | 1.30 / 1.55 | 0.19 / 0.44 |
| Packaging, noisy, halves one photosite off | 4.84 / 4.36 | 1.16 / 1.61 |
| Door, noisy, halves one photosite off | 4.74 / 3.86 | 1.05 / 1.35 |
| Blown twigs, colour as seen | 9.80 | 8.12 |
| Small text, still | 2.18 / 2.43 | 2.27 / 2.69 |
| Hair, still | 0.58 / 1.14 | 0.65 / 1.37 |

The last two are the price of judging movement more strictly: finest detail is sometimes taken for movement.

## The 20x base DNG

One simulated quad frame went through the base conversion (`remosaicBlockCfa`, Detail). With the halves one photosite
apart its edges are serrated like the owner's crop, with the same repeat of two pixels. Without the shift they are not, at
any noise level tried. `correctQuadDisparity`, which Rexture uses on lenses marked `photoPhaseFit`, removes the serration
but blurs small text. The base DNG is unchanged: that choice is the owner's.

## The first phone test crashed

Test build 7 closed the app seconds after the press. Where something moved near the picture's edge, `track()` looked for
it outside the other frame and read foreign memory; `halvesOf()` could do the same at the left and right edges. Both now stay
inside, and `Plane::sample` cannot read outside at all. Found by running the phone compiler's own code in an
emulator (`qemu-aarch64`); the desktop checks had no movement near an edge. `motion_test` now has it on all four sides, built with
checked containers, and fails on the old code.

## Open

- The shift is measured on the reference only, up to two photosites.
- Dark gaps next to blown twigs keep a faint green or blue edge.
- Blur with a short exposure shows separate images instead of a smooth trail. Freeze can still leave a softer leaf where
  nothing matches.
- Aligning and the colour map still run on the processor.

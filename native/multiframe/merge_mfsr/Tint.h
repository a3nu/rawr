#pragma once
#include "Reference.h"
namespace rawr::mfsr {
// The colour of the burst: how far red, green and blue lie from the brightness at every photosite of the reference.
// The reconstruction subtracts it from each sample before fitting brightness through samples of all colours. Without it
// a saturated edge is taken for brightness at some photosites and not at others, and the mosaic shows through the photo.
//
// All frames that agree are laid on the reference's grid, then the three colours are solved for together, smooth and linked:
// at an edge they change in the proportion in which they change around it. Ordinary and quad mosaics differ only in where
// the samples lie. What does not stand out from the noise is smoothed afterwards.
//
// False when cancelled; the map is then unchanged. The result does not depend on the thread count (0 picks).
bool makeTint(Size input,Bayer cfa,const Alignment& aligned,Tint& out,
              const std::atomic<bool>* cancel=nullptr,unsigned threads=0);
}

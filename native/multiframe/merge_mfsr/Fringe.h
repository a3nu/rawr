#pragma once
#include "Reference.h"
namespace rawr::mfsr {
// A lens puts red and blue in slightly other places than green: coloured rims on opposite sides of everything bright, in
// every frame alike. Measured from the photo, where all three colours show the same detail, as one shift and one
// magnification per colour; nothing when the places looked at disagree. `clip`: where each colour clips.
// Afterwards the colour map and the kernel use each red and blue sample where it looks (Fringe::at).
Fringe findFringe(Size input,Bayer phase,const Alignment& aligned,const std::array<float,3>& clip,unsigned threads=0);
}

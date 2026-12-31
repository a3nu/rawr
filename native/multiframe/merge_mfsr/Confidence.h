#pragma once
#include "Reference.h"
namespace rawr::mfsr {
// Diagnostic only. Not a calibrated probability or a capture decision.
struct Evidence {
    int usable{};
    float effective{},greenGap{},detail{},contrast{},flowSpread{};
    bool textured=false,sampled=false,eligible=false;
    // Exploratory sharpness check, independent of focal-length and ISO labels.
    bool fine() const { return eligible && detail*detail >= .5f*contrast*contrast; }
};
Evidence inspectPatch(Size,Bayer,const Alignment&,int cx,int cy);
}

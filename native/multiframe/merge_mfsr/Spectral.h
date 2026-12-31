#pragma once
#include "Reference.h"
namespace rawr::mfsr {
// Experimental RGGB 2x Freeze correction for a 12x12 input core.
// Centre (x,y) in raw coordinates, rows start at (2*x-12,2*y-12).
struct SpectralTile {
    double add[24][24]{}, flat{};
    double correction(int i,int j,double luma) const {return add[j][i]-flat*luma;}
};
bool spectralTile(Size s,std::span<const Frame> frames,int x,int y,SpectralTile& tile);
}

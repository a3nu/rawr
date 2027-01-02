#pragma once
#include "Draw.h"
namespace rawr::mfsr {
// For tests and tools: any row of the output, from one band that holds all of it.
class DrawAll {
    Size size;
    Bayer cfa;
    Scale scale;
    const Alignment& aligned;
    Band band;
    std::vector<_Float16> light;
public:
    DrawAll(Size s,Bayer phase,const Alignment& a,Scale k):size(s),cfa(phase),scale(k),aligned(a),band(bandOf(s,a,k,0,outputSize(s,k).h)),
        light(a.frames.size()*band.height*s.w) {
        if(drawable(s,phase,a))fillBand(s,phase,a,band,light.data()); else band.last=0;
    }
    bool row(int y,std::span<Pixel> to) const {return drawRow(size,cfa,aligned,scale,band,light.data(),y,to);}
};
}

#pragma once
#include "Spectral.h"
#include <cmath>
namespace rawr::mfsr {
// Host experiment. RGGB, Freeze, anchor zero, forced 2x only.
// Output is borrowed for one callback. Overlap tapers to the base near edges.
template<class Sink>
bool streamSpectral(Size s,const Alignment& a,Sink&& sink){
    if(s.w<24 || s.h<24 || int64_t(s.w)*s.h>16000000 || a.anchor!=0 ||
       a.frames.size()<minFrames || a.frames.size()>maxFrames || !a.frames.front().quality) return false;
    int width=outputSize(s,Scale::Double).w;
    if(width<=0) return false;
    std::vector<Pixel> row(width);
    struct Mix {double value{},flat{};};
    std::vector<Mix> ring(size_t(width)*24);
    auto weight=[](int i){ return 1-std::abs((i-11.5)/12); };
    for(int y=0;y<2*s.h;++y){
        if(y>=12 && y%12==0 && y/2+6<=s.h-12){
            for(int x=12;x<=s.w-12;x+=6){
                SpectralTile tile;
                if(!spectralTile(s,a.frames,x,y/2+6,tile)) continue;
                for(int j=0;j<24;++j) for(int i=0;i<24;++i){
                    auto& m=ring[size_t((y+j)%24)*width+2*x-12+i];
                    double w=weight(i)*weight(j);
                    m.value+=tile.add[j][i]*w; m.flat+=tile.flat*w;
                }
            }
        }
        if(!reconstructRow(s,Bayer::RGGB,a.frames,Scale::Double,Blend::Freeze,.004f,y,row,0)) return false;
        for(int x=0;x<width;++x){
            auto& m=ring[size_t(y%24)*width+x];
            auto& rgb=row[x].linear;
            double delta=m.value-m.flat*(rgb[0]+2.*rgb[1]+rgb[2])*.25;
            for(float& c:rgb) c+=float(delta);
            m={};
        }
        if(!sink(y,std::span<const Pixel>(row))) return false;
    }
    return true;
}
}

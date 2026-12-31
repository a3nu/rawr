#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <span>
namespace rawr::mfsr {
// Coefficients in the same normalized linear domain as Frame::raw,
// in raster CFA order. ISO identifies a measurement, never a universal gain.
struct Noise {
    int iso{};
    std::array<float,4> shot{},read{};
    static Noise fromProfile(int sensitivity,std::span<const double> pairs,double exposureScale=1) {
        Noise n;
        if(sensitivity<=0 || pairs.size()!=8 || !std::isfinite(exposureScale) || exposureScale<=0) return {};
        for(int i=0;i<4;++i) {
            double s=pairs[2*i]*exposureScale,o=pairs[2*i+1]*exposureScale*exposureScale;
            if(!(s>0 && s<=1 && o>=0 && o<=1)) return {};
            n.shot[i]=float(s); n.read[i]=float(o);
            if(!n.shot[i]) return {};
        }
        n.iso=sensitivity;
        return n;
    }
    float variance(int site,float x) const {
        return shot[site]*std::max(0.f,x)+read[site];
    }
};
}

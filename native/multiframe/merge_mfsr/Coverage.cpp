#include "Reference.h"
#include <algorithm>
#include <cmath>
#include <complex>

namespace rawr::mfsr {
// Conservative screening for the host adapter. A repeated phase is useful for
// denoising but provides no new spatial samples along that axis.
Decision assess(const Alignment& aligned, Scale requested) {
    Decision d{};
    if (aligned.frames.size()<minFrames || aligned.frames.size()>maxFrames ||
        aligned.anchor>=aligned.frames.size() || unsigned(requested)>2) return d;
    std::complex<double> x{}, y{}, plus{}, minus{};
    double sum=0,squares=0;
    for(const auto& f:aligned.frames) {
        if(!std::isfinite(f.dx) || !std::isfinite(f.dy) || !(f.quality>0 && f.quality<=1) ||
           !(f.sharpness>0 && f.sharpness<=1)) continue;
        double w=f.quality*f.sharpness;
        auto u=std::polar(1.,6.283185307179586*f.dx);
        auto v=std::polar(1.,6.283185307179586*f.dy);
        x+=w*u; y+=w*v; plus+=w*u*v; minus+=w*u*std::conj(v);
        sum+=w; squares+=w*w;
        ++d.usable;
    }
    if(!sum) return d;
    d.effective=sum*sum/squares;
    d.coverage=std::clamp(1.-std::max({std::abs(x),std::abs(y),
                                      std::abs(plus),std::abs(minus)})/sum,0.,1.);
    if(requested==Scale::Native || d.usable<4 || d.effective<3.5f || d.coverage<.13f)
        return d;
    d.scale=(requested==Scale::Double && d.effective>=7.5f && d.coverage>=.32f)
            ? Scale::Double : Scale::OneAndHalf;
    return d;
}
}

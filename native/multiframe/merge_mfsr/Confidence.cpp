#include "Confidence.h"
#include <algorithm>
#include <cmath>
namespace rawr::mfsr {
Evidence inspectPatch(Size s,Bayer phase,const Alignment& a,int cx,int cy) {
    Evidence d;
    if(s.w<24 || s.h<24 || int64_t(s.w)*s.h>16000000 || cx<10 || cy<10 ||
       cx>=s.w-10 || cy>=s.h-10 || unsigned(phase)>3 ||
       a.frames.size()<minFrames || a.frames.size()>maxFrames || a.anchor>=a.frames.size()) return d;
    // Probe distances to green samples in the local 2x2 repeating cell.
    // Independently check that the registered raw patch still contains gradients.
    constexpr int steps=8;
    std::array<double,steps*steps> distances;
    distances.fill(4);
    double sw=0,sw2=0,hf=0,energy=0,noise=0,span=0;
    for(const auto& f:a.frames) {
        double w=double(f.quality)*f.sharpness;
        if(!(w>=.25 && w<=1) || !f.noise.iso || f.raw.size()!=size_t(s.w)*s.h) continue;
        auto local=f.mesh.at(cx,cy);
        double dx=f.dx+local.x,dy=f.dy+local.y;
        if(!std::isfinite(dx) || !std::isfinite(dy) || std::abs(dx)>s.w || std::abs(dy)>s.h) continue;
        int u=cx+int(std::round(dx)),v=cy+int(std::round(dy));
        if(u<10 || u>=s.w-10 || v<10 || v>=s.h-10) continue;
        double flow=0;
        for(int x:{-8,8}) for(int y:{-8,8}){
            auto m=f.mesh.at(cx+x,cy+y);
            flow=std::max(flow,double(std::hypot(m.x-local.x,m.y-local.y)));
        }
        if(flow>.75) continue;
        double power=0,edge=0,var=0;
        int count=0;
        for(int y=v-8;y<v+8;++y) for(int x=u-8;x<u+8;++x){
            int site=(y&1)*2+(x&1),col=site^int(phase);
            if(col!=1 && col!=2) continue;
            auto p=f.raw.data()+size_t(y)*s.w+x;
            double mean=0,neighbors=0;
            for(int j:{-1,1}) for(int i:{-1,1}) {
                float q=p[j*s.w+i];
                mean+=q*.25; neighbors+=.25*f.noise.variance(site^3,q);
                edge+=.25*std::pow(q-*p,2);
            }
            double centre=f.noise.variance(site,*p);
            power+=std::pow(*p-mean,2)-centre-.25*neighbors;
            edge-=centre+neighbors;
            var+=centre;
            ++count;
        }
        if(!std::isfinite(power+edge+var) || var<0) continue;
        for(int j=0;j<steps;++j) for(int i=0;i<steps;++i){
            double x=(2.*i+1)/steps+dx,y=(2.*j+1)/steps+dy;
            auto& best=distances[j*steps+i];
            for(int green:{1^int(phase),2^int(phase)}){
                double rx=std::remainder(x-(green&1),2.),ry=std::remainder(y-(green>>1),2.);
                best=std::min(best,rx*rx+ry*ry);
            }
        }
        hf+=w*power/count; energy+=w*edge/count; noise+=w*var/count;
        sw+=w; sw2+=w*w; span+=w*flow; ++d.usable;
    }
    if(sw<=0) return d;
    for(double r:distances) d.greenGap+=std::sqrt(r)/distances.size();
    d.effective=sw*sw/sw2; d.flowSpread=span/sw;
    d.detail=std::sqrt(std::max(0.,hf/sw));
    d.contrast=std::sqrt(std::max(0.,energy/sw));
    // Reject noise-only estimates: allow for correlated gradient samples.
    d.textured=hf>std::max(.0001*sw,noise*.25) && hf>.18*energy;
    d.sampled=d.effective>=6 && d.greenGap<=.30f;
    d.eligible=d.sampled && d.textured && d.flowSpread<.35f;
    return d;
}
}

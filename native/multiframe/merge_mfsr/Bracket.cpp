#include "Bracket.h"
#include "Pair.h"
#include <algorithm>
#include <cmath>
namespace rawr::mfsr {
namespace {
struct Estimate { RGB mean{},variance{}; bool valid=false; };
Estimate measure(Size s,Bayer phase,float x,float y,const Companion& c){
    auto& f=c.frame;
    auto local=f.mesh.at(x,y);
    x+=local.x+f.dx; y+=local.y+f.dy;
    if(!(x>=3 && x<s.w-3 && y>=3 && y<s.h-3)) return {};
    int u=int(x),v=int(y);
    RGB weight{},square{},expected{};
    Estimate a;
    constexpr int colours[]={0,1,1,2};
    for(int j=v-2;j<=v+3;++j) for(int i=u-2;i<=u+3;++i){
        int site=(j&1)*2+(i&1),k=colours[site^int(phase)];
        float val=f.raw[size_t(j)*s.w+i];
        if(!std::isfinite(val) || val*c.ratio>=.995f) return {};
        float w=std::exp(-(c.ratio>1?.20f:.60f)*((x-i)*(x-i)+(y-j)*(y-j)));
        weight[k]+=w;
        a.mean[k]+=w*val;
        square[k]+=w*val*val;
        expected[k]+=w*f.noise.variance(site,val);
    }
    for(int k=0;k<3;++k){
        a.mean[k]/=weight[k]; a.variance[k]=expected[k]/weight[k];
        float detail=square[k]/weight[k]-a.mean[k]*a.mean[k];
        if(c.ratio>1 && detail>2.5f*a.variance[k]+.000016f) return {};
    }
    a.valid=true;
    return a;
}
}
bool supplement(Size s,Bayer phase,Scale scale,Blend mode,int y,std::span<Pixel> row,
                std::span<const Companion> aux,Corrections& edits){
    edits={};
    Size out=outputSize(s,scale);
    if(mode!=Blend::Freeze || unsigned(phase)>3 || y<0 || y>=out.h || row.size()!=size_t(out.w)
       || aux.size()>maxFrames || int64_t(s.w)*s.h>16000000) return false;
    for(auto& c:aux) if(!(c.ratio>=.125f && c.ratio<=4 && c.ratio!=1) ||
        c.frame.raw.size()!=size_t(s.w)*s.h || !c.frame.noise.iso) return false;
    for(int i=0;i<out.w;++i){
        Pixel& p=row[i];
        if(p.uncertain || p.support<3.5f) continue;
        float peak=*std::max_element(p.linear.begin(),p.linear.end());
        bool high=peak>.91f;
        if(!high && peak>=.16f) continue;
        RGB sum{},first{},variance{};
        int count=0;
        double exposure=0;
        for(auto& c:aux){
            if((c.ratio<1)!=high || !(c.frame.quality>0)) continue;
            auto a=measure(s,phase,(i+.5f)*s.w/out.w-.5f,(y+.5f)*s.h/out.h-.5f,c);
            if(!a.valid) continue;
            bool consistent=true;
            for(int k=0;k<3;++k){
                float observed=std::min(1.f,a.mean[k]);
                float tolerance=(high?.045f:.006f)+1.6f*std::sqrt(a.variance[k]);
                if(std::abs(observed-p.linear[k])>tolerance) consistent=false;
                if(count && std::abs(first[k]-a.mean[k])>.018f+2*std::sqrt(variance[k]+a.variance[k]))
                    consistent=false;
            }
            if(!consistent) continue;
            if(!count){first=a.mean;variance=a.variance;}
            for(int k=0;k<3;++k) sum[k]+=c.ratio*a.mean[k];
            exposure+=c.ratio; ++count;
        }
        if(!count || (high && count<2)) continue;
        float gain=high?std::clamp((peak-.91f)/.08f,0.f,1.f):
            std::clamp((.16f-peak)/.08f,0.f,1.f)*std::min(.35f,float(exposure/(exposure+p.support)));
        for(int k=0;k<3;++k) p.linear[k]=std::lerp(p.linear[k],float(sum[k]/exposure),gain);
        if(high) ++edits.highlights; else ++edits.shadows;
    }
    return true;
}
}
namespace rawr::mfsr {
bool alignCompanion(Size s,Bayer phase,Geometry geo,const Frame& ref,Companion& c){
    c.frame.quality=0;
    if(s.w<48 || s.h<48 || int64_t(s.w)*s.h>16000000 ||
       ref.raw.size()!=size_t(s.w)*s.h || c.frame.raw.size()!=ref.raw.size() ||
       !(c.ratio>=.125f && c.ratio<=4 && c.ratio!=1)) return false;
    // Use a common saturation point only for registration.
    float limit=.95f/std::max(1.f,c.ratio);
    Frame a=ref,b=c.frame;
    std::vector<float> left(a.raw.size()),right(b.raw.size());
    for(size_t i=0;i<left.size();++i){
        if(!std::isfinite(a.raw[i]) || !std::isfinite(b.raw[i])) return false;
        left[i]=std::min(limit,a.raw[i]);
        right[i]=std::min(limit,b.raw[i]);
    }
    a.raw=left; b.raw=right; b.quality=1;
    Pyramid cache;
    if(!registerCandidate(s,phase,geo,a,b,cache,nullptr)) return false;
    b.raw=c.frame.raw;
    c.frame=std::move(b);
    return true;
}
}

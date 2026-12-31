#include "Collector.h"
#include "Pair.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace rawr::mfsr {
namespace {
bool valid(Size s,const Buffer& b) {
    return b && b->size()==size_t(s.w)*s.h &&
        std::all_of(b->begin(),b->end(),[](float v){return std::isfinite(v);});
}
float limit(Size s,CaptureOptions o) {
    int stride=2;
    while(stride<32 && std::min(s.w,s.h)/stride>=56) stride*=2;
    int radius=searchRadius(s,o.geometry,stride,{s.w/stride,s.h/stride});
    return std::min(float(radius*stride),.12f*std::min(s.w,s.h));
}
// Compare same-colour green gradients at registered positions. The median
// across tiles prevents a moving patch from vetoing a useful background.
float detail(Size s,Bayer phase,const Frame& base,const Frame& f,float sigma) {
    std::vector<float> ratios;
    const int parity=(phase==Bayer::RGGB || phase==Bayer::BGGR);
    auto energy=[&](const Frame& t,int x,int y) {
        const auto* p=t.raw.data()+size_t(y)*s.w+x;
        float a=p[2]-p[-2],b=p[2*s.w]-p[-2*s.w];
        return std::min(.1f,a*a+b*b);
    };
    int side=std::max(16,(std::min(s.w,s.h)/8)&~1);
    int inc=std::max(2,(side/16)&~1);
    for(int j=0;j<s.h;j+=side) for(int i=0;i<s.w;i+=side) {
        auto d=f.mesh.at(i+side*.5f,j+side*.5f);
        int dx=2*int(std::round((f.dx+d.x)/2)),dy=2*int(std::round((f.dy+d.y)/2));
        double a=0,b=0,na=0,nb=0; int n=0;
        for(int y=j+2;y<std::min(j+side,s.h-2);y+=inc)
            for(int x=i+2+parity;x<std::min(i+side,s.w-2);x+=inc) {
                if(x+dx<2 || y+dy<2 || x+dx>=s.w-2 || y+dy>=s.h-2) continue;
                a+=energy(base,x,y); b+=energy(f,x+dx,y+dy);
                // Both central differences span two independent green samples.
                int site=x&1; // y and the displacement are even
                na+=base.noise.iso?base.noise.variance(site,base.raw[size_t(y)*s.w+x]):sigma*sigma;
                nb+=f.noise.iso?f.noise.variance(site,f.raw[size_t(y+dy)*s.w+x+dx]):sigma*sigma;
                ++n;
            }
        na*=4; nb*=4;
        if(n>=12 && a>2*na+n*.00004)
            ratios.push_back(float(std::max(0.,b-nb)/(a-na)));
    }
    if(ratios.size()<4) return 1;
    auto mid=ratios.begin()+ratios.size()/2;
    std::nth_element(ratios.begin(),mid,ratios.end());
    return std::sqrt(*mid);
}
}
Guide guidance(Size s,CaptureOptions o,Measurement m) {
    if(!o.guide) return {};
    if(!m.tracked || !std::isfinite(m.shift.x) || !std::isfinite(m.shift.y)) return {Signal::Lost};
    // A static point shifted right means the camera moved left. Show where
    // the user should aim to restore composition, not the gyro angle.
    float reach=limit(s,o);
    if(!(reach>0)) return {Signal::Lost};
    float x=m.shift.x/reach,y=m.shift.y/reach;
    for(int r=0;r<o.clockwise && r<360;r+=90) { float t=x; x=-y; y=t; }
    if(o.mirror) x=-x;
    float dist=std::hypot(x,y);
    float scale=std::max(1.f,dist);
    return {dist>=.85f?Signal::Recenter:dist>=.55f?Signal::NearEdge:Signal::Tracking,x/scale,y/scale};
}
Collector::Collector(Size s,Bayer phase,CaptureOptions o):size_(s),phase_(phase),options_(o) {
    if(s.w<48 || s.h<48 || int64_t(s.w)*s.h>16000000 || unsigned(phase)>3 ||
       unsigned(o.blend)>2 || o.target<minFrames || o.target>maxFrames ||
       o.timeBudgetMs<0 || o.exposureMs<1 || o.exposureMs>60000 || !(o.noise>=0 && o.noise<=1) ||
       o.clockwise<0 || o.clockwise>=360 || o.clockwise%90)
        throw std::invalid_argument("invalid MFSR collection parameters");
    if(o.blend==Blend::Blur) options_.strict=false;
    deadline_=1000+int(budget())*(std::max(34,o.exposureMs)+40);
    if(o.timeBudgetMs) deadline_=std::min(deadline_,o.timeBudgetMs);
    batch_.buffers.reserve(o.target);
    batch_.alignment.frames.reserve(o.target);
}
bool Collector::prime(Buffer b) {
    if(status_.end!=End::Running || status_.tried || !valid(size_,b)) return false;
    preview_=std::move(b);
    return true;
}
void Collector::end(End reason) {
    anchorCache_.clear(); status_.end=reason; status_.guide={}; preview_.reset();
}
void Collector::tick(int ms) {
    if(status_.end!=End::Running) return;
    lastMs_=std::max(ms,lastMs_);
    if(lastMs_>=deadline_) end(End::Timeout);
}
void Collector::stop() { if(status_.end==End::Running) end(End::Stopped); }
void Collector::cancel() {
    batch_={}; status_.kept=0; end(End::Cancelled);
}
Batch Collector::take() {
    if(status_.end==End::Running) throw std::logic_error("stop collection before take");
    Batch result=std::move(batch_); batch_={}; status_.kept=0;
    return result;
}
Reject Collector::offer(uint64_t sequence,int ms,Buffer incoming,Noise profile) {
    if(status_.end!=End::Running) return Reject::Closed;
    tick(ms);
    if(status_.end!=End::Running) return Reject::Closed;
    if(ms<lastMs_ || (haveSequence_ && sequence<=lastSequence_)) return Reject::Stale;
    lastSequence_=sequence; haveSequence_=true;
    ++status_.tried;
    auto& kept=batch_.alignment.frames;
    auto finish=[&](Reject why) {
        if(kept.size()==options_.target) end(End::Filled);
        else if(status_.tried>=budget()) end(End::Limit);
        return why;
    };
    if(!valid(size_,incoming)) {
        status_.guide=guidance(size_,options_,{{},1,false});
        return finish(Reject::Invalid);
    }
    Frame f{*incoming}; f.noise=profile;
    if(kept.empty()) {
        status_.guide={};
        if(strict() && preview_ && detail(size_,phase_,Frame{*preview_},f,options_.noise)<.70f)
            return finish(Reject::Soft);
        preview_.reset();
        status_.guide=guidance(size_,options_,{});
    } else {
        if(!registerCandidate(size_,phase_,options_.geometry,kept.front(),f,anchorCache_,options_.device)) {
            status_.guide=guidance(size_,options_,{{},1,false});
            return finish(Reject::Lost);
        }
        float score=detail(size_,phase_,kept.front(),f,options_.noise);
        status_.guide=guidance(size_,options_,{{f.dx,f.dy},score,true});
        if(strict() && std::hypot(f.dx,f.dy)>limit(size_,options_)) return finish(Reject::Drift);
        if(options_.blend!=Blend::Blur && score<(strict()?.7f:.32f)) return finish(Reject::Soft);
        f.sharpness=std::clamp(score,.15f,1.f);
        // Spend at most one quarter of the target on avoiding repeated Bayer
        // phases. Leave enough attempts to finish even on a steady tripod.
        if(strict() && kept.size()>=2 && status_.tried-kept.size()<=options_.target/4 &&
           budget()-status_.tried>=options_.target-kept.size()) {
            for(const auto& prev:kept)
                if(std::hypot(std::remainder(f.dx-prev.dx,2.f),std::remainder(f.dy-prev.dy,2.f))<.08f)
                    return finish(Reject::Duplicate);
        }
    }
    batch_.buffers.push_back(std::move(incoming));
    kept.push_back(std::move(f)); status_.kept=kept.size();
    // Require two consecutive blocks with adequate coverage and predicted
    // precision. Do not shorten strict replacement bursts or timed trails.
    if(options_.adaptive && !strict() && options_.blend==Blend::Freeze &&
       kept.size()>=24 && kept.size()<options_.target && kept.size()%4==0){
        auto d=assess(batch_.alignment,Scale::Double);
        float worst=0;
        for(const Frame& sample:kept){
            if(!sample.noise.iso){ worst=1; break; }
            for(int site=0;site<4;++site){
                float v=sample.noise.variance(site,.12f);
                if(!(v>0 && v<1)){ worst=1; break; }
                worst=std::max(worst,v);
            }
        }
        bool ready=d.coverage>=.55f && d.effective>=.90f*kept.size() &&
                   worst<=.003f*.003f*d.effective;
        stable_=ready?stable_+1:0;
        if(stable_>=2){ end(End::Converged); return Reject::None; }
    }
    return finish(Reject::None);
}
}

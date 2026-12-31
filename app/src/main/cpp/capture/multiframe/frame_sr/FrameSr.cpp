#ifdef FRAME_SR_GLES
#include "Freeze.h"
#endif
#ifdef FRAME_SR_HOST_REPORT
#include <cstdio>
#endif
#include "FrameSr.h"
#include "geometry/CfaPattern.h"
#include "Reference.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <thread>

namespace rawrcam::frame_sr {
using namespace rawr::mfsr;
namespace {
bool stopped(const Request& r) {
    return r.cancel && r.cancel->load(std::memory_order_relaxed);
}
double now(){
    return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
Status run(const Request& r,Result& result) {
    if(stopped(r))return Status::Cancelled;
    if(!r.ordinaryBayer || r.cfa>3 || r.frames.size()<minFrames || r.frames.size()>maxFrames ||
       !r.frames.front() || !(r.equivalentMm>0 && r.equivalentMm<=1000) ||
       r.scaleX2<2 || r.scaleX2>4)return Status::Invalid;
    const auto& first=*r.frames.front();
    if(first.width<256 || first.height<256 || first.width>16384 || first.height>16384 ||
       !eligible({int(first.width),int(first.height)}))return Status::Invalid;
    const auto phase=Bayer(r.cfa);
    const auto scale=Scale(r.scaleX2-2);
    // First prototype supports native-sized output with a centered zoom crop.
    // Keep the sensor origin even and each output dimension even.
    const auto dim=[&](unsigned n){return (n*2/r.scaleX2)/4*4;};
    const Size roi{int(dim(first.width)),int(dim(first.height))};
    const Size size=outputSize(roi,scale);
    if(int64_t(size.w)*size.h>12500000)return Status::Invalid;
    Result out{};
    const double started=now();
    out.width=size.w; out.height=size.h;
    out.left=(first.width-roi.w)/4*2; out.top=(first.height-roi.h)/4*2;
    out.cropWidth=roi.w; out.cropHeight=roi.h;
    std::vector<std::vector<float>> planes(r.frames.size());
    std::vector<Frame> frames;
    for(size_t i=0;i<r.frames.size();++i){
        if(stopped(r))return Status::Cancelled;
        const auto* src=r.frames[i];
        if(!src || src->width!=first.width || src->height!=first.height ||
           src->packedRowStrideBytes<src->width*2 ||
           uint64_t(src->packedRowStrideBytes)*src->height>src->raw16.size())return Status::Invalid;
        const auto& meta=src->metadata;
        if(meta.exposureTimeNs<=0 || meta.exposureTimeNs!=first.metadata.exposureTimeNs ||
           meta.sensitivity<=0 || meta.sensitivity!=first.metadata.sensitivity ||
           meta.postRawSensitivityBoost!=first.metadata.postRawSensitivityBoost)return Status::Invalid;
        const auto black=geometry::reorderRggbByCode(meta.blackLevelPhysicalRggb,r.cfa);
        const float white=meta.effectiveWhiteLevel;
        for(float b:black)if(!(b>=0 && b+1<=white && white<=65535))return Status::Invalid;
        auto& plane=planes[i];
        plane.resize(size_t(roi.w)*roi.h);
        for(int y=0;y<roi.h;++y){
            const auto* row=src->raw16.data()+size_t(y+out.top)*src->packedRowStrideBytes+2*out.left;
            for(int x=0;x<roi.w;++x){
                float b=black[2*(y&1)+(x&1)];
                plane[size_t(y)*roi.w+x]=(float(row[2*x]+256*row[2*x+1])-b)/(white-b);
            }
        }
        Frame f{plane};
        f.noise=Noise::fromProfile(meta.sensitivity,meta.sensorNoiseProfile);
        frames.push_back(f);
    }
    const double prepared=now();
    out.prepareMs=float(prepared-started);
    Alignment aligned;
    if(!alignBurst(roi,phase,frames,aligned,0,{r.equivalentMm,1,{int(first.width),int(first.height)}},r.cancel))
        return stopped(r)?Status::Cancelled:Status::Failed;
    auto info=assess(aligned,scale);
    const double registered=now();
    out.alignMs=float(registered-prepared);
#ifdef FRAME_SR_HOST_REPORT
    std::fprintf(stderr,"aligned %zu effective %.3f coverage %.5f supported_scale_x2 %d\n",
                 info.usable,info.effective,info.coverage,int(info.scale)+2);
#endif
    if(info.usable<4 || info.scale!=scale)return Status::LowSupport;
    out.usable=unsigned(info.usable); out.reference=unsigned(aligned.anchor); out.coverage=info.coverage;
    const auto& metadata=r.frames[aligned.anchor]->metadata;
    const auto black=geometry::reorderRggbByCode(metadata.blackLevelPhysicalRggb,r.cfa);
    out.pixels.resize(size_t(size.w)*size.h*2);
    if(r.useGles){
#ifdef FRAME_SR_GLES
        Freeze device(r.glesVariant);
        std::vector<std::array<float,4>> rgb;
        std::vector<float> mosaic;
        const bool direct=r.glesVariant&kFreezeCfaOutput;
        const bool drawn=direct ? device.renderCfa(roi,phase,scale,aligned,mosaic,r.cancel,r.glesStats)
                                : device.render(roi,phase,scale,aligned,rgb,r.cancel,r.glesStats);
        if(!drawn)return stopped(r)?Status::Cancelled:Status::Failed;
        const double rendered=now();
        out.renderMs=float(rendered-registered);
        for(int y=0;y<size.h;++y){
            if(stopped(r))return Status::Cancelled;
            for(int x=0;x<size.w;++x){
                unsigned site=2*(y&1)+(x&1), k=site^r.cfa;
                size_t p=size_t(y)*size.w+x;
                float v=direct ? mosaic[p] : rgb[p][(k>>1)+(k&1)];
                int code=int(std::clamp(black[site]+v*(metadata.effectiveWhiteLevel-black[site]),0.f,metadata.effectiveWhiteLevel)+.5f);
                out.pixels[2*p]=uint8_t(code);out.pixels[2*p+1]=uint8_t(code>>8);
            }
        }
        out.convertMs=float(now()-rendered);
        result=std::move(out);return Status::Ok;
#else
        return Status::Failed;
#endif
    }
    std::atomic<int> next{0};
    std::atomic<bool> failed{false};
    auto worker=[&]{
        try {
            std::vector<Pixel> row(size.w);
            while(!failed.load() && !stopped(r)){
                int y=next.fetch_add(1);
                if(y>=size.h)break;
                if(!reconstructRow(roi,phase,aligned.frames,scale,Blend::Freeze,.004f,y,row,aligned.anchor)){
                    failed=true;break;
                }
                for(int x=0;x<size.w;++x){
                    unsigned site=2*(y&1)+(x&1);
                    unsigned k=site^r.cfa;
                    float value=row[x].linear[(k>>1)+(k&1)];
                    if(!std::isfinite(value)){failed=true;return;}
                    int v=int(std::clamp(black[site]+value*(metadata.effectiveWhiteLevel-black[site]),
                                         0.f,metadata.effectiveWhiteLevel)+.5f);
                    size_t p=2*(size_t(y)*size.w+x);
                    out.pixels[p]=uint8_t(v);out.pixels[p+1]=uint8_t(v>>8);
                }
            }
        }catch(...){failed=true;}
    };
    std::vector<std::thread> workers;
    workers.reserve(3);
    try{for(int i=0;i<3;++i)workers.emplace_back(worker);}
    catch(...){failed=true;}
    worker();
    for(auto& t:workers)t.join();
    if(stopped(r))return Status::Cancelled;
    if(failed)return Status::Failed;
    out.renderMs=float(now()-registered);
    result=std::move(out);
    return Status::Ok;
}
}
Status merge(const Request& r,Result& result) noexcept {
    try{return run(r,result);}catch(...){return Status::Failed;}
}
}

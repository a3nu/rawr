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
// The 12.5 MP class includes 4096 x 3072 readouts.
constexpr int64_t maxOutputPixels=12'600'000;
Status run(const Request& r,Result& result) {
    if(stopped(r))return Status::Cancelled;
    const size_t count=r.load?r.loadCount:r.frames.size();
    if(!r.ordinaryBayer || r.cfa>3 || count<minFrames || count>maxFrames || r.preferred>=count ||
       !(r.equivalentMm>0 && r.equivalentMm<=1000) || r.scaleX2<2 || r.scaleX2>4 ||
       !(r.codeScale>0 && r.codeScale<=65535))return Status::Invalid;
    const auto phase=Bayer(r.cfa);
    const auto scale=Scale(r.scaleX2-2);
    const double started=now();
    Result out{};
    std::vector<std::vector<float>> planes(count);
    std::vector<metadata::FrameMetadataSnapshot> metadata(count);
    std::vector<Frame> frames;
    unsigned width=0,height=0,areaLeft=0,areaTop=0,areaWidth=0,areaHeight=0;
    Size roi{},size{};
    for(size_t i=0;i<count;++i){
        if(stopped(r))return Status::Cancelled;
        const auto* src=r.load?r.load(i):r.frames[i];
        if(!src)return r.load?Status::Failed:Status::Invalid;
        if(i==0){
            width=src->width; height=src->height;
            if(width<256 || height<256 || width>16384 || height>16384 ||
               !eligible({int(width),int(height)}))return Status::Invalid;
            const bool whole=!r.areaWidth || !r.areaHeight;
            areaLeft=whole?0:r.areaLeft; areaTop=whole?0:r.areaTop;
            areaWidth=whole?width:r.areaWidth; areaHeight=whole?height:r.areaHeight;
            if((areaLeft|areaTop)&1 || areaWidth>width || areaLeft>width-areaWidth ||
               areaHeight>height || areaTop>height-areaHeight ||
               areaWidth<256 || areaHeight<256)return Status::Invalid;
            // Native-sized output with a centred zoom crop. Keep the sensor origin even and
            // each output dimension even.
            const auto dim=[&](unsigned n){return (n*2/r.scaleX2)/4*4;};
            roi={int(dim(areaWidth)),int(dim(areaHeight))};
            size=outputSize(roi,scale);
            if(int64_t(size.w)*size.h>maxOutputPixels)return Status::Invalid;
            out.width=size.w; out.height=size.h;
            out.left=areaLeft+(areaWidth-roi.w)/4*2; out.top=areaTop+(areaHeight-roi.h)/4*2;
            out.cropWidth=roi.w; out.cropHeight=roi.h;
        }
        if(src->width!=width || src->height!=height ||
           src->packedRowStrideBytes<src->width*2 ||
           uint64_t(src->packedRowStrideBytes)*src->height>src->raw16.size())return Status::Invalid;
        const auto& meta=src->metadata;
        metadata[i]=meta;
        const auto& first=metadata[0];
        if(meta.exposureTimeNs<=0 || meta.exposureTimeNs!=first.exposureTimeNs ||
           meta.sensitivity<=0 || meta.sensitivity!=first.sensitivity ||
           meta.postRawSensitivityBoost!=first.postRawSensitivityBoost)return Status::Invalid;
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
    if(!alignBurst(roi,phase,frames,aligned,r.preferred,{r.equivalentMm,1,{int(areaWidth),int(areaHeight)}},r.cancel))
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
    const auto& reference=metadata[aligned.anchor];
    const auto black=geometry::reorderRggbByCode(reference.blackLevelPhysicalRggb,r.cfa);
    const float white=reference.effectiveWhiteLevel;
    const float maxCode=std::min(65535.f,white*r.codeScale);
    // Linear value at an output CFA site to its stored code.
    const auto code=[&](unsigned site,float value){
        return int(std::clamp((black[site]+value*(white-black[site]))*r.codeScale,0.f,maxCode)+.5f);
    };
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
                const int stored=code(site,v);
                out.pixels[2*p]=uint8_t(stored);out.pixels[2*p+1]=uint8_t(stored>>8);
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
                    const int v=code(site,value);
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

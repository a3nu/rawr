#ifdef FRAME_SR_HOST_REPORT
#include <cstdio>
#endif
#include "FrameSr.h"
#include "geometry/CfaPattern.h"
#include "Deblur.h"
#include "Draw.h"
#include "Fringe.h"
#include "Reference.h"
#include "Shoulder.h"
#include "Tint.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <new>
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
// The CPU needs about a second per frame and 12 MP of output: it takes the frames nearest the reference.
constexpr size_t maxCpuFrames(Scale scale){return scale==Scale::Native?16:scale==Scale::OneAndHalf?12:8;}
constexpr float softSharpness=.8f;
constexpr size_t minStrictFrames=8;
// Without strict selection too, a frame that is clearly blurred costs more detail than it saves noise.
constexpr float blurredSharpness=.7f;
size_t minSharpFrames(size_t frames){return std::max<size_t>(4,frames/3);}

// A frame without a usable noise profile gets a typical one for its ISO: the GPU needs a model, and
// it only sets how strongly flat areas are pooled and how much difference counts as movement.
Noise noiseOf(const metadata::FrameMetadataSnapshot& meta){
    if(auto n=Noise::fromProfile(meta.sensitivity,meta.sensorNoiseProfile);n.iso)return n;
    const double shot=std::clamp(meta.sensitivity/100.*2.5e-5,1e-6,.05);
    double pairs[8];
    for(int k=0;k<4;++k){pairs[2*k]=shot;pairs[2*k+1]=9*shot*shot;}
    return Noise::fromProfile(meta.sensitivity,pairs);
}
// The reconstruction takes four frames or more: fill up with frames it ignores.
void pad(std::vector<Frame>& frames){
    while(frames.size()<minFrames){
        Frame unused=frames.front();
        unused.quality=0; unused.mesh={}; unused.steady={};
        frames.push_back(unused);
    }
}
size_t usable(const Alignment& a){
    return size_t(std::count_if(a.frames.begin(),a.frames.end(),[](const Frame& f){return f.quality>0;}));
}
// One frame: the kernel's colour-guided interpolation needs a pair, so the frame stands in for its own
// partner, each with twice the noise. Together they weigh exactly what the one frame knows.
Alignment alone(const Frame& frame){
    Alignment out;
    Frame f=frame;
    f.dx=f.dy=0; f.mesh={}; f.steady={}; f.quality=1; f.sharpness=1;
    for(float& v:f.noise.shot)v=std::min(1.f,2*v);
    for(float& v:f.noise.read)v=std::min(1.f,2*v);
    out.frames={f,f};
    pad(out.frames);
    return out;
}
Status run(const Request& r,Result& result) {
    if(stopped(r))return Status::Cancelled;
    const size_t count=r.load?r.loadCount:r.frames.size();
    if(!r.knownMosaic || (r.deblur && !r.linearRgb) || r.cfa>3 || count<1 || count>maxFrames || r.preferred>=count ||
       !(r.equivalentMm>0 && r.equivalentMm<=1000) || r.scaleX2<2 || r.scaleX2>4 ||
       !(r.codeScale>0 && r.codeScale<=65535))return Status::Invalid;
    if(!r.gains.empty() && (r.gains.size()!=count ||
       !std::all_of(r.gains.begin(),r.gains.end(),[](float g){return g>=.94f && g<=1.06f;})))return Status::Invalid;
    for(float g:r.balance)if(!(g>=.25f && g<=8))return Status::Invalid;
    const auto phase=Bayer(r.cfa+(r.quad?4:0));
    const unsigned period=r.quad?4:2; // of the mosaic, in photosites
    // Gain of each CFA site, in raster order.
    std::array<float,4> siteGain{};
    for(unsigned k=0;k<4;++k){const unsigned c=k^r.cfa;siteGain[k]=r.balance[(c>>1)+(c&1)];}
    const auto scale=Scale(r.scaleX2-2);
    const double started=now();
    Result out{};
    std::vector<std::vector<float>> planes;
    std::vector<metadata::FrameMetadataSnapshot> metadata;
    std::vector<size_t> source; // index in the request of each loaded frame
    planes.reserve(count);
    std::vector<Frame> frames;
    unsigned width=0,height=0,areaLeft=0,areaTop=0,areaWidth=0,areaHeight=0;
    Size roi{},size{};
    for(size_t i=0;i<count;++i){
        if(stopped(r))return Status::Cancelled;
        const auto* src=r.load?r.load(i):r.frames[i];
        if(!src){
            if(r.load)continue; // one unreadable frame is not worth the photo
            return Status::Invalid;
        }
        if(frames.empty()){
            width=src->width; height=src->height;
            if(width<256 || height<256 || width>16384 || height>16384 ||
               !eligible({int(width),int(height)}))return Status::Invalid;
            const bool whole=!r.areaWidth || !r.areaHeight;
            areaLeft=whole?0:r.areaLeft; areaTop=whole?0:r.areaTop;
            areaWidth=whole?width:r.areaWidth; areaHeight=whole?height:r.areaHeight;
            if((areaLeft|areaTop)%period || areaWidth>width || areaLeft>width-areaWidth ||
               areaHeight>height || areaTop>height-areaHeight ||
               areaWidth<256 || areaHeight<256)return Status::Invalid;
            // The whole image area, enlarged. Multiples of four keep the sensor origin and every
            // output size even.
            roi={int(areaWidth/4*4),int(areaHeight/4*4)};
            size=outputSize(roi,scale);
            out.width=size.w; out.height=size.h;
            const auto centred=[&](unsigned spare){return spare/(2*period)*period;};
            out.left=areaLeft+centred(areaWidth-roi.w); out.top=areaTop+centred(areaHeight-roi.h);
            out.cropWidth=roi.w; out.cropHeight=roi.h;
        }
        if(src->width!=width || src->height!=height ||
           src->packedRowStrideBytes<src->width*2 ||
           uint64_t(src->packedRowStrideBytes)*src->height>src->raw16.size())return Status::Invalid;
        const auto& meta=src->metadata;
        metadata.push_back(meta);
        source.push_back(i);
        const auto& first=metadata[0];
        if(meta.exposureTimeNs<=0 || meta.sensitivity<=0 ||
           (r.gains.empty() && (meta.exposureTimeNs!=first.exposureTimeNs || meta.sensitivity!=first.sensitivity)))
            return Status::Invalid;
        const float gain=r.gains.empty()?1.f:r.gains[i];
        const auto black=geometry::reorderRggbByCode(meta.blackLevelPhysicalRggb,r.cfa);
        const float white=meta.effectiveWhiteLevel;
        for(float b:black)if(!(b>=0 && b+1<=white && white<=65535))return Status::Invalid;
        auto& plane=planes.emplace_back();
        plane.resize(size_t(roi.w)*roi.h);
        for(int y=0;y<roi.h;++y){
            const auto* row=src->raw16.data()+size_t(y+out.top)*src->packedRowStrideBytes+2*out.left;
            for(int x=0;x<roi.w;++x){
                const int site=cfaSite(phase,x,y);
                const float b=black[site];
                const float v=(float(row[2*x]+256*row[2*x+1])-b)/(white-b);
                // A clipped sample stays clipped: scaled down it would tint blown highlights.
                plane[size_t(y)*roi.w+x]=(v<.98f?v*gain:v)*siteGain[site];
            }
        }
        Frame f{plane};
        f.noise=noiseOf(meta);
        for(int k=0;k<4;++k){
            f.noise.shot[k]=std::min(1.f,f.noise.shot[k]*siteGain[k]);
            f.noise.read[k]=std::min(1.f,f.noise.read[k]*siteGain[k]*siteGain[k]);
        }
        frames.push_back(f);
    }
    if(frames.empty())return Status::Failed;
    // The requested reference, or the readable frame nearest to it.
    size_t preferred=0;
    const auto away=[&](size_t i){return source[i]>r.preferred?source[i]-r.preferred:r.preferred-source[i];};
    for(size_t i=1;i<source.size();++i)if(away(i)<away(preferred))preferred=i;
    const double prepared=now();
    out.prepareMs=float(prepared-started);
    Alignment aligned;
    if(frames.size()>1){
        pad(frames);
        for(Blend blend:{r.motion==Motion::Blur?Blend::Blur:r.motion==Motion::Remove?Blend::Remove:Blend::Freeze,Blend::Freeze}){
            if(!alignBurst(roi,phase,frames,aligned,preferred,{r.equivalentMm,1,{int(areaWidth),int(areaHeight)}},
                           r.cancel,0,blend)){
                if(stopped(r))return Status::Cancelled;
                aligned={};
                break;
            }
            out.blurred=r.strict?unsigned(dropSoft(aligned,softSharpness,minStrictFrames)):0;
            out.blurred+=unsigned(dropSoft(aligned,blurredSharpness,minSharpFrames(usable(aligned))));
            if(blend==Blend::Freeze)break;
            reveal(roi,aligned);
            // Two frames cannot tell what moved: then the reference decides.
            if(aligned.blend==blend){out.motion=r.motion;break;}
        }
    }
    size_t reference=aligned.frames.empty()?preferred:aligned.anchor;
    size_t kept=usable(aligned);
    Decision info{};
    if(kept>=2){
        info=assess(aligned,scale);
        out.support=kept<4?Support::Few:scale!=Scale::Native && info.scale!=scale?Support::Limited:Support::Full;
    }else{
        kept=1;
        Halves halves=std::move(aligned.halves);
        aligned=alone(frames[reference]);
        aligned.halves=std::move(halves);
        out.motion=Motion::Freeze;
        out.support=Support::Single;
    }
    // Where the lens puts red and blue, and what blown highlights need, before anything compares the colours.
    Shoulder shoulder;
    try{
        aligned.fringe=findFringe(roi,phase,aligned,r.balance);
        shoulder.find(roi,phase,r.balance,aligned.frames);
        for(auto& plane:planes)
            for(const Frame& f:aligned.frames)if(f.quality>0 && f.raw.data()==plane.data()){
                shoulder.press(roi,phase,f,plane);
                break;
            }
    }catch(const std::bad_alloc&){return Status::Failed;}
    const double placed=now();
    out.alignMs=float(placed-prepared);
    // The colour of the burst and what the drawing needs to know of every place, for the GPU and the CPU alike.
    const bool coloured=makeTint(roi,phase,aligned,aligned.tint,r.cancel);
    if(stopped(r))return Status::Cancelled;
    if(!coloured || !drawable(roi,phase,aligned))return Status::Failed;
    const double registered=now();
    out.colourMs=float(registered-placed);
#ifdef FRAME_SR_HOST_REPORT
    std::fprintf(stderr,"aligned %zu effective %.3f coverage %.5f supported_scale_x2 %d support %d\n",
                 kept,info.effective,info.coverage,int(info.scale)+2,int(out.support));
#endif
    out.usable=unsigned(kept); out.reference=unsigned(source[reference]); out.coverage=info.coverage;
    const auto& rggb=metadata[reference].blackLevelPhysicalRggb;
    const auto black=geometry::reorderRggbByCode(rggb,r.cfa);
    const std::array<float,3> blackRgb{rggb[0],.5f*(rggb[1]+rggb[2]),rggb[3]};
    const float white=metadata[reference].effectiveWhiteLevel;
    const float maxCode=std::min(65535.f,white*r.codeScale);
    const auto code=[&](float zero,float value){
        return int(std::clamp((zero+value*(white-zero))*r.codeScale,0.f,maxCode)+.5f);
    };
    const size_t samples=r.linearRgb?3:1;
    out.pixels.resize(size_t(size.w)*size.h*2*samples);
    // One output pixel from its three linear colours. False when a value is not a number.
    const auto store=[&](int x,int y,const auto& rgb){
        auto* p=out.pixels.data()+(size_t(y)*size.w+x)*2*samples;
        const auto put=[&](size_t i,int v){p[2*i]=uint8_t(v);p[2*i+1]=uint8_t(v>>8);};
        const auto light=[&](int c,float v){
            return shoulder.restore(c,(x+.5f)*roi.w/size.w-.5f,(y+.5f)*roi.h/size.h-.5f,v);
        };
        if(r.linearRgb){
            for(size_t c=0;c<3;++c){
                if(!std::isfinite(rgb[c]))return false;
                put(c,code(blackRgb[c],light(int(c),rgb[c])/r.balance[c]));
            }
            return true;
        }
        const unsigned site=2*(y&1)+(x&1), k=site^r.cfa;
        const int c=int((k>>1)+(k&1));
        const float v=light(c,rgb[c])/siteGain[site];
        if(!std::isfinite(v))return false;
        put(0,code(black[site],v));
        return true;
    };
    // How many frames agree, on average over cells of the output: the noise left there.
    constexpr int cell=16;
    const int cellsX=(size.w+cell-1)/cell,cellsY=(size.h+cell-1)/cell;
    std::vector<std::atomic<uint32_t>> agreed(r.deblur?size_t(cellsX)*cellsY:0);
    const auto agree=[&](int x,int y,float support){
        if(r.deblur)agreed[size_t(y/cell)*cellsX+x/cell].fetch_add(uint32_t(support*64),std::memory_order_relaxed);
    };
    const auto clearAgreed=[&]{for(auto& a:agreed)a.store(0,std::memory_order_relaxed);};
    const auto finish=[&]{
        if(!r.deblur || kept<2)return true;
        const double begun=now();
        // Blocks of rows, each from the merged values: the rows around a block's edges are kept before any is changed.
        constexpr int b=Deblur::border,high=64;
        const int blocks=(size.h+high-1)/high;
        const size_t rowValues=size_t(size.w)*3;
        auto* codes=reinterpret_cast<uint16_t*>(out.pixels.data());
        std::vector<uint16_t> edges(size_t(blocks)*2*b*rowValues);
        for(int k=1;k<blocks;++k){
            const int first=k*high-b,count=std::min(2*b,size.h-first);
            std::copy_n(codes+size_t(first)*rowValues,size_t(count)*rowValues,edges.data()+size_t(k)*2*b*rowValues);
        }
        const Deblur blur(scale);
        const Noise& model=aligned.frames[aligned.anchor].noise;
        float shot=0,read=0;
        for(int k=0;k<4;++k){shot+=.25f*model.shot[k];read+=.25f*model.read[k];}
        std::array<float,3> toLight{},toCode{},zero{};
        for(int c=0;c<3;++c){
            zero[c]=blackRgb[c]*r.codeScale;
            toCode[c]=(white-blackRgb[c])*r.codeScale/r.balance[c];
            toLight[c]=1/toCode[c];
        }
        const float clipped=blackRgb[1]*r.codeScale+.98f*(white-blackRgb[1])*r.codeScale;
        const float fade=1/(.08f*(white-blackRgb[1])*r.codeScale);
        std::atomic<int> next{0};
        std::atomic<bool> bad{false};
        const auto work=[&]{
            try{
                const int w=size.w+2*b;
                std::vector<float> y(size_t(w)*(high+2*b)),noise(size_t(size.w)*high),change(noise.size());
                for(int k;!bad.load() && !stopped(r) && (k=next.fetch_add(1))<blocks;){
                    const int top=k*high,h=std::min(high,size.h-top);
                    for(int j=-b;j<h+b;++j){
                        const int line=std::clamp(top+j,0,size.h-1);
                        // Rows of this block near its edges may not have been changed yet; the others belong to
                        // another thread: both are read from the copies.
                        const int lower=(line+b)/high,upper=lower*high-b;
                        const uint16_t* from=lower>0 && lower<blocks && line<upper+2*b
                            ?edges.data()+(size_t(lower)*2*b+size_t(line-upper))*rowValues
                            :codes+size_t(line)*rowValues;
                        float* to=y.data()+size_t(j+b)*w;
                        for(int x=0;x<size.w;++x)
                            to[x+b]=.25f*(from[3*x]-zero[0])*toLight[0]+.5f*(from[3*x+1]-zero[1])*toLight[1]+
                                    .25f*(from[3*x+2]-zero[2])*toLight[2];
                        for(int x=0;x<b;++x){to[x]=to[b];to[b+size.w+x]=to[b+size.w-1];}
                    }
                    for(int j=0;j<h;++j){
                        const int cy=(top+j)/cell;
                        for(int x=0;x<size.w;++x){
                            const int cx=x/cell;
                            const int area=std::min(cell,size.w-cx*cell)*std::min(cell,size.h-cy*cell);
                            const float frames=agreed[size_t(cy)*cellsX+cx].load(std::memory_order_relaxed)/(64.f*area);
                            const float light=std::max(0.f,y[size_t(j+b)*w+x+b]);
                            // With two frames or fewer the detail is interpolation: leave it alone.
                            noise[size_t(j)*size.w+x]=(shot*light+read)/std::max(frames,.1f)+(frames<2?1.f:0.f);
                        }
                    }
                    blur.run(y.data(),size.w,h,noise.data(),change.data());
                    for(int j=0;j<h;++j){
                        uint16_t* p=codes+size_t(top+j)*rowValues;
                        for(int x=0;x<size.w;++x,p+=3){
                            float d=change[size_t(j)*size.w+x];
                            if(d==0)continue;
                            // Blown highlights keep their shape and colour.
                            const float most=std::max({p[0],p[1],p[2]});
                            d*=std::clamp((clipped-most)*fade,0.f,1.f);
                            for(int c=0;c<3;++c)p[c]=uint16_t(std::clamp(p[c]+d*toCode[c],0.f,maxCode)+.5f);
                        }
                    }
                }
            }catch(...){bad=true;}
        };
        std::vector<std::thread> pool;
        const unsigned extra=std::clamp(std::thread::hardware_concurrency(),2u,8u)-1;
        pool.reserve(extra);
        try{for(unsigned i=0;i<extra;++i)pool.emplace_back(work);}catch(...){}
        work();
        for(auto& t:pool)t.join();
        out.deblurMs=float(now()-begun);
        return !bad.load();
    };
#ifdef FRAME_SR_GLES
    if(r.useGles){
        // Bands of whole rows arrive one at a time; their rows are converted side by side.
        const unsigned lanes=std::clamp(std::thread::hardware_concurrency(),1u,4u);
        const auto take=[&](int first,int last,const std::array<float,4>* rows){
            std::atomic<bool> good{true};
            const auto convert=[&](int from,int to){
                std::vector<std::array<float,4>> row(size.w);
                for(int y=from;y<to && good.load(std::memory_order_relaxed);++y){
                    // Memory shared with the GPU can be slow to read: once, in order.
                    std::copy_n(rows+size_t(y-first)*size.w,size.w,row.data());
                    for(int x=0;x<size.w;++x){
                        if(!store(x,y,row[x])){good=false;return;}
                        agree(x,y,row[x][3]);
                    }
                }
            };
            std::vector<std::thread> pool;
            const auto part=[&](unsigned t){return first+int(int64_t(last-first)*t/lanes);};
            unsigned started=1;
            try{
                pool.reserve(lanes-1);
                for(;started<lanes;++started)pool.emplace_back(convert,part(started),part(started+1));
            }catch(...){}
            convert(first,part(1));
            if(started<lanes)convert(part(started),last); // what no thread could be started for
            for(auto& t:pool)t.join();
            return good.load();
        };
        bool drawn=false;
        DrawGpu::Stats stats;
        // Out of memory here must not lose the photo: the CPU path needs far less.
        try{
            DrawGpu device;
            drawn=device.draw(roi,phase,scale,aligned,take,r.cancel,&stats);
        }catch(const std::bad_alloc&){}
        if(stopped(r))return Status::Cancelled;
        if(drawn){
            out.renderMs=float(now()-registered);
            out.gpuWaitMs=float(stats.waitMs);
#ifdef FRAME_SR_HOST_REPORT
            std::fprintf(stderr,"draw fill %.0f wait %.0f convert %.0f buffers %.0f MB\n",stats.fillMs,stats.waitMs,stats.sinkMs,stats.bufferBytes/1e6);
#endif
            if(!finish())return Status::Failed;
            result=std::move(out);
            return Status::Ok;
        }
    }
#endif
    if(r.useGles && r.beforeCpu)r.beforeCpu();
    clearAgreed(); // bands the GPU delivered before it gave up
    out.cpu=true;
    if(const size_t most=maxCpuFrames(scale);kept>most){
        std::vector<size_t> order;
        for(size_t i=0;i<aligned.frames.size();++i)if(aligned.frames[i].quality>0 && i!=aligned.anchor)order.push_back(i);
        const auto distance=[&](size_t i){return i>aligned.anchor?i-aligned.anchor:aligned.anchor-i;};
        std::stable_sort(order.begin(),order.end(),[&](size_t a,size_t b){return distance(a)<distance(b);});
        for(size_t i=most-1;i<order.size();++i)aligned.frames[order[i]].quality=0;
        out.usable=unsigned(most);
        if(scale!=Scale::Native && assess(aligned,scale).scale!=scale)out.support=Support::Limited;
    }
    std::atomic<int> next{0};
    std::atomic<bool> failed{false};
    constexpr int high=32; // rows of a band: each thread draws its own
    auto worker=[&]{
        try {
            std::vector<Pixel> row(size.w);
            std::vector<_Float16> light;
            while(!failed.load() && !stopped(r)){
                const int first=high*next.fetch_add(1);
                if(first>=size.h)break;
                const int last=std::min(first+high,size.h);
                const Band band=bandOf(roi,aligned,scale,first,last);
                light.resize(aligned.frames.size()*band.height*roi.w);
                fillBand(roi,phase,aligned,band,light.data(),1);
                for(int y=first;y<last && !stopped(r);++y){
                    if(!drawRow(roi,phase,aligned,scale,band,light.data(),y,row)){failed=true;return;}
                    for(int x=0;x<size.w;++x){
                        if(!store(x,y,row[x].linear)){failed=true;return;}
                        agree(x,y,row[x].support);
                    }
                }
            }
        }catch(...){failed=true;}
    };
    std::vector<std::thread> workers;
    const unsigned helpers=std::clamp(std::thread::hardware_concurrency(),2u,8u)-1;
    workers.reserve(helpers);
    // A thread which cannot start only costs speed.
    try{for(unsigned i=0;i<helpers;++i)workers.emplace_back(worker);}catch(...){}
    worker();
    for(auto& t:workers)t.join();
    if(stopped(r))return Status::Cancelled;
    if(failed)return Status::Failed;
    out.renderMs=float(now()-registered);
    if(!finish())return Status::Failed;
    if(stopped(r))return Status::Cancelled;
    result=std::move(out);
    return Status::Ok;
}
}
Status merge(const Request& r,Result& result) noexcept {
    try{return run(r,result);}catch(...){return Status::Failed;}
}
}

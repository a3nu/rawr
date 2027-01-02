#include "Freeze.h"
#include "HostGL.h"
#include "Tint.h"
#include <algorithm>
#include <iostream>
#include <cstdlib>
extern "C" {
void* eglGetDisplay(void*);
unsigned eglInitialize(void*,int*,int*);
unsigned eglChooseConfig(void*,const int*,void**,int,int*);
void* eglCreateContext(void*,void*,void*,const int*);
unsigned eglMakeCurrent(void*,void*,void*,void*);
unsigned eglDestroyContext(void*,void*);
unsigned eglTerminate(void*);
}
using namespace rawr::mfsr;
void check(bool ok,int line){
    if(!ok){ std::cerr<<"FAIL line "<<line<<'\n';std::exit(1); }
}
#define CHECK(x) check((x),__LINE__)
#include <cmath>
#include <random>
#include <iomanip>
// Variant output in the control layout. CFA variants carry one channel per site.
struct Output { std::vector<std::array<float,4>> rgb; std::vector<float> cfa; };
bool render(Freeze& gpu,Size s,Bayer phase,Scale scale,const Alignment& a,Output& out,
            const std::atomic<bool>* cancel=nullptr){
    if(gpu.variant()&kFreezeCfaOutput)return gpu.renderCfa(s,phase,scale,a,out.cfa,cancel);
    return gpu.render(s,phase,scale,a,out.rgb,cancel);
}
int channelAt(int x,int y,Bayer phase){
    return cfaColour(Bayer(cfaOrder(phase)),x,y); // the output mosaic is always an ordinary one
}
void run(int part){
    Size s{90,70};
    std::mt19937 gen(190);
    std::vector<std::vector<float>> raw(32,std::vector<float>(s.w*s.h));
    Alignment plain{};
    for(int i=0;i<32;i++){
        for(int y=0;y<s.h;y++)for(int x=0;x<s.w;x++){
            float v=.36f+.15f*std::sin(.19f*x+.08f*y)+.07f*((x&1)-(y&1));
            if(y<19)v=.12f;
            if(x>55+i%7 && x<72+i%7 && y>26)v=.75f;
            raw[i][y*s.w+x]=v+float(int(gen()%201)-100)*.00015f;
        }
        Frame f{raw[i]};
        if(i){
            f.dx=float(int(gen()%151)-75)*.07f;
            f.dy=float(int(gen()%151)-75)*.05f;
            f.mesh={3,3,{}};
            for(int k=0;k<9;k++)f.mesh.residual.push_back({.025f*k,-.017f*k});
            f.sharpness=.7f+.01f*(i%25);
        }
        // One place moved far on its own, and a map of what is the same.
        if(i && i%4==0)f.mesh.residual[4]={7.3f,-6.1f};
        f.steady={s.w/4,s.h/4,{}};
        for(int y=0;y<s.h/4;y++)for(int x=0;x<s.w/4;x++)
            f.steady.same.push_back(uint8_t(x>12 && x<16+i%5?0:y<3?gen()%256:255));
        f.noise.iso=800;f.noise.shot={.0002f,.0003f,.0004f,.0005f};f.noise.read.fill(1.e-6f);
        if(i==3)f.quality=0;
        plain.frames.push_back(f);
    }
    Halves halves{(s.w+15)/16,(s.h+15)/16,{}};
    for(int y=0;y<halves.rows;y++)for(int x=0;x<halves.columns;x++)halves.shift.push_back({x<2?0:.3f*x,-.2f*y});
    // Control first: every bit-exact variant is compared with its output.
    constexpr unsigned variants[]={kFreezeControl,kFreezeReuseBuffers,kFreezeCfaOutput,kFreezeCompactTap,
        kFreezeMixedTap,kFreezeAsyncReadback,kFreezeSmallTiles,
        kFreezeCfaOutput|kFreezeCompactTap|kFreezeAsyncReadback,
        kFreezeCfaOutput|kFreezeMixedTap|kFreezeAsyncReadback|kFreezeSmallTiles,
        kFreezeQuad,kFreezeQuad|kFreezeCompactTap|kFreezeAsyncReadback,
        kFreezeQuad|kFreezeCfaOutput|kFreezeCompactTap|kFreezeAsyncReadback|kFreezeSmallTiles,
        kFreezeTint,kFreezeTint|kFreezeCompactTap|kFreezeAsyncReadback,
        kFreezeTint|kFreezeQuad,kFreezeTint|kFreezeQuad|kFreezeCompactTap|kFreezeAsyncReadback};
    CHECK(!Freeze(kFreezeQuad|kFreezeMixedTap).ready());
    std::vector<std::vector<std::array<float,4>>> control;
    // In four parts that can run side by side; each starts with its control.
    constexpr int parts[]={0,9,12,14,16};
    for(int v=part<0?0:parts[part];v<(part<0?16:parts[part+1]);++v){
        const unsigned variant=variants[v];
        const int quad=variant&kFreezeQuad?4:0;
        const auto bggr=Bayer(int(Bayer::BGGR)+quad);
        const bool isControl=!(variant&~(kFreezeQuad|kFreezeTint));
        const bool tinted=variant&kFreezeTint;
        if(isControl)control.clear();
        Freeze gpu(variant); CHECK(gpu.ready());
        const bool cfa=variant&kFreezeCfaOutput;
        double worstRms=0,worstPeak=0,worstSupport=0,worstControl=0;
        size_t index=0;
        Output result;
        for(int n:{4,12,30,32})for(int k=0;k<3;k++){
            auto phase=Bayer((n/2+k)%4+quad);
            auto scale=Scale(k);
            auto out=outputSize(s,scale);
            Alignment burst=plain;burst.frames.resize(n);
            burst.anchor=k==1?1:0;
            burst.blend=Blend((k+n/4)%3);
            if(tinted && quad)burst.halves=halves;
            if(tinted)CHECK(makeTint(s,phase,burst,burst.tint));
            CHECK(render(gpu,s,phase,scale,burst,result));
            CHECK((cfa?result.cfa.size():result.rgb.size())==size_t(out.w)*out.h);
            if(isControl)control.push_back(result.rgb);
            const auto& base=control[index++];
            std::vector<Pixel> row(out.w);
            double sq=0,peak=0,support=0;
            size_t values=0;
            for(int y=0;y<out.h;y++){
                CHECK(reconstructRow(s,phase,burst.frames,scale,burst.blend,.004f,y,row,burst.anchor,
                                     Pooling::Adaptive,tinted?&burst.tint:nullptr,&burst.halves));
                for(int x=0;x<out.w;x++){
                    const size_t i=size_t(y)*out.w+x;
                    if(!cfa)support=std::max(support,std::abs(double(result.rgb[i][3])-row[x].support));
                    for(int c=0;c<3;c++){
                        if(cfa && c!=channelAt(x,y,phase))continue;
                        float v=cfa?result.cfa[i]:result.rgb[i][c];
                        double e=std::abs(double(v)-row[x].linear[c]);
                        sq+=e*e;peak=std::max(peak,e);++values;
                        worstControl=std::max(worstControl,std::abs(double(v)-base[i][c]));
                    }
                }
            }
            double rms=std::sqrt(sq/values);
            if(isControl)std::cout<<"n="<<n<<" scale="<<1+.5*k<<" cfa="<<int(phase)<<" blend="<<int(burst.blend)<<" pixels="<<size_t(out.w)*out.h
                                 <<" rmse="<<rms<<" peak="<<peak<<" support_delta="<<support<<std::endl;
            worstRms=std::max(worstRms,rms);worstPeak=std::max(worstPeak,peak);
            worstSupport=std::max(worstSupport,support);
            CHECK(rms<1.e-4 && peak<.002 && support<.002);
        }
        // Declines leave the previous output alone and the context stays usable.
        Output prev=result;
        Alignment a=plain;
        if(tinted){CHECK(makeTint(s,bggr,a,a.tint));CHECK(!render(gpu,s,bggr,Scale::Double,plain,result));}
        auto unchanged=[&]{return result.rgb==prev.rgb && result.cfa==prev.cfa;};
        std::atomic<bool> stop{true};
        CHECK(!render(gpu,s,bggr,Scale::Double,a,result,&stop) && unchanged());
        auto invalid=a;invalid.frames[1].mesh.residual[0].x=11.f;
        CHECK(!render(gpu,s,bggr,Scale::Double,invalid,result) && unchanged());
        for(auto& f:invalid.frames){f.quality=0;f.mesh={};}
        CHECK(!render(gpu,s,bggr,Scale::Double,invalid,result) && unchanged());
        // Quad samples need the quad program, and the other way round.
        CHECK(!render(gpu,s,Bayer(int(bggr)^4),Scale::Double,a,result) && unchanged());
        auto unprofiled=a;unprofiled.frames[0].noise={};
        CHECK(!render(gpu,s,bggr,Scale::Double,unprofiled,result) && unchanged());
        CHECK(render(gpu,s,bggr,Scale::Double,a,result));
        std::cout<<"variant="<<variant<<" worst_rmse="<<worstRms<<" worst_peak="<<worstPeak
                 <<" support_delta="<<worstSupport<<" max_delta_to_control="<<worstControl<<std::endl;
    }
    std::cout<<"PASS"<<std::endl;
}
int main(int argc,char** argv){
    void* d=eglGetDisplay(nullptr);
    CHECK(d && eglInitialize(d,nullptr,nullptr));
    int attrs[]={0x3040,64,0x3033,1,0x3038},n=0;
    void* config=nullptr;
    CHECK(eglChooseConfig(d,attrs,&config,1,&n) && n==1);
    int ctx[]={0x3098,3,0x3038};
    void* c=eglCreateContext(d,config,nullptr,ctx);
    CHECK(c && eglMakeCurrent(d,nullptr,nullptr,c));
    std::cout<<glGetString(0x1F01)<<std::endl;
    run(argc>1?std::clamp(std::atoi(argv[1]),0,3):-1);
    eglMakeCurrent(d,nullptr,nullptr,nullptr);
    eglDestroyContext(d,c);
    eglTerminate(d);
}
